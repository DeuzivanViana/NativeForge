#include "engine/asset_previews.h"

#include <algorithm>

#include "engine/exact_frames.h"

namespace claquete::engine {
namespace {

constexpr size_t kMostWishes = 60;       // older ones have scrolled away
constexpr size_t kMostThumbnails = 400;  // about 20 MB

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

AssetPreviews::AssetPreviews(media::MediaLibrary& library, Graphics& graphics, std::function<void()> wake)
    : library_(library), graphics_(graphics), wake_(std::move(wake)), thumbnailThread_([this] { makeThumbnails(); }), waveformThread_([this] { makeWaveforms(); }) {}

AssetPreviews::~AssetPreviews() {
    {
        const std::lock_guard lock(mutex_);
        ending_.cancel();
    }
    wished_.notify_all();
    thumbnailThread_.join();
    waveformThread_.join();
}

std::shared_ptr<const Pixels> AssetPreviews::thumbnail(const timeline::Asset& asset, Micros time) {
    const Moment moment{asset.id, asset.kind == timeline::AssetKind::Image ? 0 : std::clamp<Micros>(time, 0, std::max<Micros>(asset.duration - 1, 0)) / kThumbnailStep * kThumbnailStep};
    {
        const std::lock_guard lock(mutex_);
        const auto [thumbnail, isNew] = thumbnails_.try_emplace(moment);
        thumbnail->second.lastUse = ++use_;
        if (!isNew) return thumbnail->second.pixels;
        thumbnailWishes_.push_back({moment, asset});
        if (thumbnailWishes_.size() > kMostWishes) {
            thumbnails_.erase(thumbnailWishes_.front().moment);  // asked for again when it comes back
            thumbnailWishes_.erase(thumbnailWishes_.begin());
        }
    }
    wished_.notify_all();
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
    const std::unique_ptr<OffscreenPainter> painter = graphics_.makeOffscreen();
    timeline::Project project;
    std::unique_ptr<ExactFrames> frames;  // the file of the last wish stays open
    std::unique_lock lock(mutex_);
    for (;;) {
        wished_.wait(lock, [this] { return ending_.cancelled() || !thumbnailWishes_.empty(); });
        if (ending_.cancelled()) return;
        const Wish wish = std::move(thumbnailWishes_.back());
        thumbnailWishes_.pop_back();
        lock.unlock();
        if (!frames || project.assets.front().id != wish.asset.id) {
            frames.reset();
            project = projectOf(wish.asset);
            frames = std::make_unique<ExactFrames>(library_, project);
        }
        const int width = std::clamp(static_cast<int>(kThumbnailHeight * project.canvas.aspect()) / 2 * 2, 16, kThumbnailHeight * 3);
        auto pixels = painter ? std::make_shared<const Pixels>(painter->paint(render::planFrame(project, wish.moment.time), *frames, width, kThumbnailHeight)) : nullptr;
        lock.lock();
        if (thumbnailWishes_.empty()) {
            lock.unlock();
            frames.reset();  // gives the decoder back
            lock.lock();
        }
        thumbnails_[wish.moment].pixels = std::move(pixels);
        forgetOld();
        lock.unlock();
        if (wake_) wake_();
        lock.lock();
    }
}

void AssetPreviews::forgetOld() {
    if (thumbnails_.size() <= kMostThumbnails) return;
    const auto oldest = std::min_element(thumbnails_.begin(), thumbnails_.end(), [](const auto& a, const auto& b) { return a.second.lastUse < b.second.lastUse; });
    std::erase_if(thumbnailWishes_, [&](const Wish& wish) { return wish.moment == oldest->first; });
    thumbnails_.erase(oldest);
}

void AssetPreviews::makeWaveforms() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wished_.wait(lock, [this] { return ending_.cancelled() || !waveformWishes_.empty(); });
        if (ending_.cancelled()) return;
        const timeline::Asset asset = std::move(waveformWishes_.back());
        waveformWishes_.pop_back();
        lock.unlock();
        std::shared_ptr<const audio::Waveform> waveform;
        if (const std::unique_ptr<media::AudioReader> reader = library_.openAudio(asset.path)) {
            waveform = std::make_shared<const audio::Waveform>(audio::waveformOf(*reader, ending_));
        }
        lock.lock();
        waveforms_[asset.id] = std::move(waveform);
        lock.unlock();
        if (wake_) wake_();
        lock.lock();
    }
}

}  // namespace claquete::engine
