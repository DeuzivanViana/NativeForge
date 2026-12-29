#include "engine/preview_frames.h"

#include <algorithm>

namespace claquete::engine {
namespace {

constexpr size_t kMostIdle = 2;  // streams kept open though nothing shows them; phones have few decoders

}  // namespace

// ---------------------------------------------------------------- Stream

PreviewFrames::Stream::Stream(media::MediaLibrary& library, const timeline::Asset& file, const std::function<void()>& wake)
    : asset(file.id), thread_([this, &library, file, wake] { work(library, file, wake); }) {}

PreviewFrames::Stream::~Stream() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
    }
    changed_.notify_one();
    thread_.join();
}

void PreviewFrames::Stream::wish(Micros time) {
    {
        const std::lock_guard lock(mutex_);
        if (wish_ == time) return;
        wish_ = time;
    }
    changed_.notify_one();
}

media::FramePtr PreviewFrames::Stream::newest() const {
    const std::lock_guard lock(mutex_);
    return newest_;
}

bool PreviewFrames::Stream::settled() const {
    const std::lock_guard lock(mutex_);
    return done_ == wish_;
}

void PreviewFrames::Stream::work(media::MediaLibrary& library, timeline::Asset file, const std::function<void()>& wake) {
    const bool isImage = file.kind == timeline::AssetKind::Image;
    const media::FramePtr image = isImage ? library.loadImage(file.path) : nullptr;
    const std::unique_ptr<media::VideoReader> reader = isImage ? nullptr : library.openVideo(file.path);
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return ends_ || wish_ != done_; });
        if (ends_) return;
        const Micros time = wish_;
        lock.unlock();
        media::FramePtr frame = reader ? reader->frameAt(time) : image;
        lock.lock();
        if (frame) std::swap(newest_, frame);
        done_ = time;
        lock.unlock();
        frame.reset();  // the old picture may take the decoder's lock, so not inside of ours
        if (wake) wake();
        lock.lock();
    }
}

// ---------------------------------------------------------------- PreviewFrames

void PreviewFrames::request(const timeline::Project& project, const render::FramePlan& now, const std::vector<render::NeededFrame>& soon) {
    use_++;
    for (const render::NeededFrame& needed : render::neededFrames(now)) ask(project, needed);
    for (const render::NeededFrame& needed : soon) {
        const auto open = streams_.find(needed.clip);
        if (open == streams_.end() || open->second->lastUse != use_) ask(project, needed);
    }

    std::vector<std::pair<uint64_t, timeline::ClipId>> idle;
    for (const auto& [clip, stream] : streams_) {
        if (stream->lastUse != use_) idle.emplace_back(stream->lastUse, clip);
    }
    std::sort(idle.begin(), idle.end());
    for (size_t i = 0; i + kMostIdle < idle.size(); i++) streams_.erase(idle[i].second);
}

void PreviewFrames::ask(const timeline::Project& project, const render::NeededFrame& needed) {
    const timeline::Asset* asset = project.asset(needed.source.asset);
    if (asset == nullptr) return;
    std::unique_ptr<Stream>& stream = streams_[needed.clip];
    if (!stream || stream->asset != asset->id) {
        stream.reset();  // first, so that its decoder is free
        stream = std::make_unique<Stream>(library_, *asset, wake_);
    }
    stream->lastUse = use_;
    stream->wish(needed.source.time);
}

media::FramePtr PreviewFrames::frame(timeline::ClipId clip, timeline::AssetId, Micros) {
    const auto stream = streams_.find(clip);
    return stream == streams_.end() ? nullptr : stream->second->newest();
}

bool PreviewFrames::settled() const {
    return std::all_of(streams_.begin(), streams_.end(), [this](const auto& entry) { return entry.second->lastUse != use_ || entry.second->settled(); });
}

}  // namespace claquete::engine
