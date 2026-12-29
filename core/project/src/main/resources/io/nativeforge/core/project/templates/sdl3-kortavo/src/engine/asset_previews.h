#pragma once

#include <array>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "audio/analysis.h"
#include "engine/devices.h"
#include "engine/preview_cache.h"
#include "media/media_library.h"
#include "timeline/project.h"

namespace kortavo::engine {

// Small pictures and waveforms of files, for the timeline. They are made on threads of their own as they are asked for,
// the last wish first: that is what the screen shows now. A picture comes twice: one a decoder has at hand from about
// that time, and when nothing else is waiting the right one. What was made once is kept in a folder.
class AssetPreviews {
public:
    static constexpr Micros kThumbnailStep = kSecond;  // one picture for each second of a video
    static constexpr int kThumbnailHeight = 112;

    // `wake` is called from the threads when there is something new.
    AssetPreviews(media::MediaLibrary& library, Graphics& graphics, std::string folder, std::function<void()> wake);
    ~AssetPreviews();

    // Until it is there, the nearest there is, or null. The file must stay as it is while the object lives.
    std::shared_ptr<const Pixels> thumbnail(const timeline::Asset& asset, Micros time);
    std::shared_ptr<const audio::Waveform> waveform(const timeline::Asset& asset);

private:
    struct Moment {
        timeline::AssetId asset;
        Micros time;
        auto operator<=>(const Moment&) const = default;
    };
    struct Wish {
        Moment moment;
        timeline::Asset asset;
    };

    std::shared_ptr<const Pixels> nearest(const Moment& moment) const;
    void makeThumbnails();
    void makeWaveforms();
    void forgetOld();

    media::MediaLibrary& library_;
    Graphics& graphics_;
    std::function<void()> wake_;
    PreviewCache cache_;
    Progress ending_;  // cancelled when the threads must stop

    std::mutex mutex_;  // of everything below
    std::condition_variable wished_;
    std::vector<Wish> thumbnailWishes_, laterWishes_;  // later: the right picture for one that is only near
    std::vector<timeline::Asset> waveformWishes_;
    struct Thumbnail {
        std::shared_ptr<const Pixels> pixels;  // null while it is being made, or when it cannot be
        uint64_t lastUse = 0;
    };
    std::map<Moment, Thumbnail> thumbnails_;
    std::map<timeline::AssetId, std::shared_ptr<const audio::Waveform>> waveforms_;
    uint64_t use_ = 0;
    std::array<std::thread, 2> thumbnailThreads_;
    std::thread waveformThread_;
};

}  // namespace kortavo::engine
