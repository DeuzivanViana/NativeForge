#include "engine/asset_previews.h"

#include <algorithm>
#include <iterator>

#include "base/threads.h"
#include "engine/exact_frames.h"

namespace kortavo::engine {
namespace {

constexpr size_t kMostWishes = 60;       // older ones have scrolled away
constexpr size_t kMostThumbnails = 400;  // about 30 MB
constexpr int kFarthestStandIn = 12;     // steps from a picture that is missing to one shown in its place

// A project that shows nothing but the asset.
timeline::Project projectOf(const timeline::Asset& asset) {
    timeline::Project project;
    project.canvas.ratioWidth = std::max(asset.width, 1);
    project.canvas.ratioHeight = std::max(asset.height, 1);
    project.assets = {asset};
    timeline::Clip clip;
    clip.id = timeline::ClipId{1};
    clip.duration = std::max(asset.duration, kSecond);
    clip.content = timeline::MediaContent{asset.id, 0, 1, true, false};
    project.main().clips = {clip};
    return project;
}

}  // namespace

AssetPreviews::AssetPreviews(media::MediaLibrary& library, Graphics& graphics, std::string folder, std::function<void()> wake)
    : library_(library), graphics_(graphics), wake_(std::move(wake)), cache_(std::move(folder)), waveformThread_([this] { makeWaveforms(); }) {
    for (std::thread& thread : thumbnailThreads_) thread = std::thread([this] { makeThumbnails(); });
}

AssetPreviews::~AssetPreviews() {
    {
        const std::lock_guard lock(mutex_);
        ending_.cancel();
    }
    wished_.notify_all();
    for (std::thread& thread : thumbnailThreads_) thread.join();
    waveformThread_.join();
}

std::shared_ptr<const Pixels> AssetPreviews::thumbnail(const timeline::Asset& asset, Micros time) {
    const Moment moment{asset.id, asset.kind == timeline::AssetKind::Image ? 0 : std::clamp<Micros>(time, 0, std::max<Micros>(asset.duration - 1, 0)) / kThumbnailStep * kThumbnailStep};
    {
        const std::lock_guard lock(mutex_);
        const auto [thumbnail, isNew] = thumbnails_.try_emplace(moment);
        thumbnail->second.lastUse = ++use_;
        if (!isNew) return thumbnail->second.pixels ? thumbnail->second.pixels : nearest(moment);
        thumbnailWishes_.push_back({moment, asset});
        if (thumbnailWishes_.size() > kMostWishes) {
            thumbnails_.erase(thumbnailWishes_.front().moment);  // asked for again when it comes back
            thumbnailWishes_.erase(thumbnailWishes_.begin());
        }
    }
    wished_.notify_all();
    const std::lock_guard lock(mutex_);
    return nearest(moment);
}

std::shared_ptr<const Pixels> AssetPreviews::nearest(const Moment& moment) const {
    const auto here = thumbnails_.lower_bound(moment);
    auto after = here, before = here;
    for (int i = 0; i < kFarthestStandIn; i++) {
        if (before != thumbnails_.begin() && std::prev(before)->first.asset == moment.asset && (--before)->second.pixels) return before->second.pixels;
        if (after != thumbnails_.end() && after->first.asset == moment.asset) {
            if (after->second.pixels) return after->second.pixels;
            ++after;
        }
    }
    return nullptr;
}

std::shared_ptr<const audio::Waveform> AssetPreviews::waveform(const timeline::Asset& asset) {
    {
        const std::lock_guard lock(mutex_);
        const auto [waveform, isNew] = waveforms_.try_emplace(asset.id);
        if (!isNew) return waveform->second;
        waveformWishes_.push_back(asset);
    }
    wished_.notify_all();
    return nullptr;
}

void AssetPreviews::makeThumbnails() {
    stepBack();
    std::unique_ptr<OffscreenPainter> painter;  // made when it is needed: often the disk has all there is to show
    timeline::Project project;
    std::unique_ptr<ExactFrames> frames;  // the file of the last wish stays open
    const auto lasts = [](Wish& wish, std::vector<Wish>& wishes) {
        if (wishes.empty()) return false;
        wish = std::move(wishes.back());
        wishes.pop_back();
        return true;
    };
    std::unique_lock lock(mutex_);
    for (;;) {
        wished_.wait(lock, [this] { return ending_.cancelled() || !thumbnailWishes_.empty() || !laterWishes_.empty(); });
        if (ending_.cancelled()) return;
        Wish wish;
        const bool isNear = lasts(wish, thumbnailWishes_);
        if (!isNear) lasts(wish, laterWishes_);
        lock.unlock();

        std::shared_ptr<const Pixels> pixels = isNear ? cache_.picture(wish.asset, wish.moment.time) : nullptr;
        const bool wasKept = pixels != nullptr;
        if (!wasKept) {
            if (!painter) painter = graphics_.makeOffscreen();
            if (!frames || project.assets.front().id != wish.asset.id) {
                frames.reset();
                project = projectOf(wish.asset);
                frames = std::make_unique<ExactFrames>(library_, project);
            }
            const bool isImage = wish.asset.kind == timeline::AssetKind::Image;
            frames->beNear(isNear && !isImage);
            const int width = std::clamp(static_cast<int>(kThumbnailHeight * project.canvas.aspect()) / 2 * 2, 16, kThumbnailHeight * 3);
            if (painter) pixels = std::make_shared<const Pixels>(painter->paint(render::planFrame(project, wish.moment.time), *frames, width, kThumbnailHeight));
            const bool missed = frames->missedOne();
            if (missed) frames.reset();  // no decoder was free: the next time it may be
            if (missed && isNear) pixels = nullptr;
            if (pixels && !missed && !isNear) cache_.add(wish.asset, wish.moment.time, *pixels);
        }

        lock.lock();
        const auto thumbnail = thumbnails_.find(wish.moment);
        if (thumbnail != thumbnails_.end()) {
            if (pixels) thumbnail->second.pixels = std::move(pixels);
            // Those that scrolled away in the meantime are not worth a second look.
            if (isNear && !wasKept) {
                laterWishes_.push_back(std::move(wish));
                if (laterWishes_.size() > kMostWishes) laterWishes_.erase(laterWishes_.begin());
            }
        }
        forgetOld();
        const bool rests = thumbnailWishes_.empty() && laterWishes_.empty();
        lock.unlock();
        if (rests) frames.reset();  // gives the decoder back
        if (wake_) wake_();
        lock.lock();
    }
}

void AssetPreviews::forgetOld() {
    if (thumbnails_.size() <= kMostThumbnails) return;
    const auto oldest = std::min_element(thumbnails_.begin(), thumbnails_.end(), [](const auto& a, const auto& b) { return a.second.lastUse < b.second.lastUse; });
    for (std::vector<Wish>* wishes : {&thumbnailWishes_, &laterWishes_}) std::erase_if(*wishes, [&](const Wish& wish) { return wish.moment == oldest->first; });
    thumbnails_.erase(oldest);
}

void AssetPreviews::makeWaveforms() {
    stepBack();
    std::unique_lock lock(mutex_);
    for (;;) {
        wished_.wait(lock, [this] { return ending_.cancelled() || !waveformWishes_.empty(); });
        if (ending_.cancelled()) return;
        const timeline::Asset asset = std::move(waveformWishes_.back());
        waveformWishes_.pop_back();
        lock.unlock();
        std::shared_ptr<const audio::Waveform> waveform = cache_.waveform(asset);
        if (!waveform) {
            if (const std::unique_ptr<media::AudioReader> reader = library_.openAudio(asset.path)) {
                waveform = std::make_shared<const audio::Waveform>(audio::waveformOf(*reader, ending_));
                if (!ending_.cancelled()) cache_.add(asset, *waveform);
            }
        }
        lock.lock();
        waveforms_[asset.id] = std::move(waveform);
        lock.unlock();
        if (wake_) wake_();
        lock.lock();
    }
}

}  // namespace kortavo::engine
