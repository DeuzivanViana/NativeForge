#include "engine/preview_frames.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace kortavo::engine {
namespace {

constexpr size_t kMostIdle = 2;     // streams kept open though nothing shows them; phones have few decoders
constexpr size_t kMostClosing = 2;  // with more on their way out, new ones wait
constexpr Micros kJump = kSecond / 2;  // from here on, a rough picture comes before the right one
constexpr auto kPatience = std::chrono::milliseconds(120);  // then what a slow decoder has reached is shown
constexpr int kTries = 6;
constexpr auto kTryAgain = std::chrono::milliseconds(120);

}  // namespace

// ---------------------------------------------------------------- Stream

PreviewFrames::Stream::Stream(media::MediaLibrary& library, const timeline::Asset& file, const std::function<void()>& wake, media::FramePtr first)
    : asset(file.id), path(file.path), newest_(std::move(first)), thread_([this, &library, file, wake] { work(library, file, wake); }) {}

PreviewFrames::Stream::~Stream() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
    }
    changed_.notify_one();
    thread_.join();
}

void PreviewFrames::Stream::wish(Micros time, bool moves) {
    {
        const std::lock_guard lock(mutex_);
        moves_ = moves;
        if (wish_ == time) return;
        if (std::llabs(time - wish_) > kJump) hurry_ = true;
        wish_ = time;
    }
    changed_.notify_one();
}

Micros PreviewFrames::Stream::wished() const {
    const std::lock_guard lock(mutex_);
    return wish_;
}

media::FramePtr PreviewFrames::Stream::newest() const {
    const std::lock_guard lock(mutex_);
    return newest_;
}

bool PreviewFrames::Stream::settled() const {
    const std::lock_guard lock(mutex_);
    return done_ == wish_ && !rough_;
}

void PreviewFrames::Stream::work(media::MediaLibrary& library, timeline::Asset file, const std::function<void()>& wake) {
    const bool isImage = file.kind == timeline::AssetKind::Image;
    std::unique_ptr<media::VideoReader> reader;
    int tries = 0;
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return ends_ || wish_ != done_ || rough_; });
        if (ends_) return;
        const Micros time = wish_;
        const bool moves = moves_;
        const bool jumps = done_ < 0 || std::llabs(time - done_) > kJump;
        hurry_ = false;
        lock.unlock();

        media::FramePtr frame;
        bool there = true;
        if (isImage) {
            frame = library.loadImage(file.path);
        } else {
            // A phone may have no decoder left for a moment, while another program or clip gives one back.
            if (!reader) {
                reader = library.openVideo(file.path);
                if (reader) reader->stopWhen(&hurry_);
            }
            if (reader) frame = jumps ? reader->frameNear(time) : moves ? reader->frameBy(time, kPatience, there) : reader->frameAt(time);
        }
        // A decoder that has failed will not come back: phones take them away for other apps, and some just stop.
        if (!frame && !hurry_) reader.reset();

        lock.lock();
        if (!frame && hurry_) {
            done_ = -1;
            continue;
        }
        if (!frame && !isImage && ++tries < kTries) {
            changed_.wait_for(lock, kTryAgain, [this] { return ends_; });
            continue;
        }
        tries = 0;
        done_ = time;
        rough_ = frame != nullptr && (jumps || !there) && !isImage;
        if (frame) std::swap(newest_, frame);
        lock.unlock();
        frame.reset();  // the old picture may take the decoder's lock, so not inside of ours
        if (wake) wake();
        lock.lock();
    }
}

// ---------------------------------------------------------------- Closer

PreviewFrames::Closer::Closer(std::function<void()> wake) : wake_(std::move(wake)), thread_([this] { work(); }) {}

PreviewFrames::Closer::~Closer() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void PreviewFrames::Closer::close(std::unique_ptr<Stream> stream) {
    {
        const std::lock_guard lock(mutex_);
        streams_.push_back(std::move(stream));
        pending_++;
    }
    changed_.notify_all();
}

size_t PreviewFrames::Closer::pending() const {
    const std::lock_guard lock(mutex_);
    return pending_;
}

void PreviewFrames::Closer::waitUntilDone() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return pending_ == 0; });
}

void PreviewFrames::Closer::work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return ends_ || !streams_.empty(); });
        if (streams_.empty()) return;
        std::vector<std::unique_ptr<Stream>> closing = std::exchange(streams_, {});
        lock.unlock();
        const size_t count = closing.size();
        closing.clear();
        lock.lock();
        pending_ -= count;
        changed_.notify_all();
        lock.unlock();
        if (wake_) wake_();
        lock.lock();
    }
}

// ---------------------------------------------------------------- PreviewFrames

void PreviewFrames::request(const timeline::Project& project, const render::FramePlan& now, const std::vector<render::NeededFrame>& soon) {
    use_++;
    waiting_ = false;
    const std::vector<render::NeededFrame> shown = render::neededFrames(now);
    wanted_.clear();
    for (const render::NeededFrame& needed : shown) wanted_.insert(needed.clip);
    // What is seen now goes first: it may take a decoder from what comes soon.
    for (const render::NeededFrame& needed : shown) ask(project, needed, true);
    for (const render::NeededFrame& needed : soon) {
        if (!wanted_.insert(needed.clip).second) continue;
        ask(project, needed, false);
    }
    closeIdle(kMostIdle);
}

void PreviewFrames::ask(const timeline::Project& project, const render::NeededFrame& needed, bool isShown) {
    const timeline::Asset* asset = project.asset(needed.source.asset);
    if (asset == nullptr) return;
    timeline::Asset file = *asset;
    if (fileOf_) file.path = fileOf_(*asset);
    media::FramePtr before;
    auto open = streams_.find(needed.clip);
    if (open != streams_.end() && (open->second->asset != asset->id || open->second->path != file.path)) {
        if (open->second->asset == asset->id) before = open->second->newest();
        closer_.close(std::move(open->second));
        streams_.erase(open);
        open = streams_.end();
    }
    if (open == streams_.end()) {
        std::unique_ptr<Stream> stream;
        if (const auto spare = spareFor(file, needed.source.time); spare != streams_.end()) {
            stream = std::move(spare->second);
            streams_.erase(spare);
        } else {
            if (closer_.pending() >= kMostClosing) {
                waiting_ |= isShown;
                return;
            }
            stream = std::make_unique<Stream>(library_, file, wake_, std::move(before));
        }
        open = streams_.emplace(needed.clip, std::move(stream)).first;
    }
    open->second->lastUse = use_;
    open->second->wish(needed.source.time, playing_);
}

PreviewFrames::Streams::iterator PreviewFrames::spareFor(const timeline::Asset& file, Micros time) {
    auto best = streams_.end();
    Micros nearest = 0;
    for (auto stream = streams_.begin(); stream != streams_.end(); ++stream) {
        if (stream->second->asset != file.id || stream->second->path != file.path || wanted_.count(stream->first) != 0) continue;
        const Micros away = std::llabs(stream->second->wished() - time);
        if (best != streams_.end() && away >= nearest) continue;
        best = stream;
        nearest = away;
    }
    return best;
}

void PreviewFrames::closeIdle(size_t keep) {
    std::vector<std::pair<uint64_t, timeline::ClipId>> idle;
    for (const auto& [clip, stream] : streams_) {
        if (stream->lastUse != use_) idle.emplace_back(stream->lastUse, clip);
    }
    std::sort(idle.begin(), idle.end());
    for (size_t i = 0; i + keep < idle.size(); i++) {
        const auto stream = streams_.find(idle[i].second);
        closer_.close(std::move(stream->second));
        streams_.erase(stream);
    }
}

void PreviewFrames::forgetAll() {
    for (auto& [clip, stream] : streams_) closer_.close(std::move(stream));
    streams_.clear();
    closer_.waitUntilDone();
}

media::FramePtr PreviewFrames::frame(timeline::ClipId clip, timeline::AssetId, Micros) {
    const auto stream = streams_.find(clip);
    return stream == streams_.end() ? nullptr : stream->second->newest();
}

bool PreviewFrames::settled() const {
    return !waiting_ && std::all_of(streams_.begin(), streams_.end(), [this](const auto& entry) { return entry.second->lastUse != use_ || entry.second->settled(); });
}

}  // namespace kortavo::engine
