#pragma once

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
#include "media/media_library.h"
#include "timeline/project.h"

namespace claquete::engine {

// Small pictures and waveforms of files, for the timeline. They are made on two threads as they are asked for, the last
// wish first: that is what the screen shows now.
class AssetPreviews {
public:
    static constexpr Micros kThumbnailStep = kSecond;  // one picture for each second of a video
    static constexpr int kThumbnailHeight = 112;

    // `wake` is called from the threads when there is something new.
    AssetPreviews(media::MediaLibrary& library, Graphics& graphics, std::function<void()> wake);
    ~AssetPreviews();

    // Null until it is there. The file must stay as it is while the object lives.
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

    void makeThumbnails();
    void makeWaveforms();
    void forgetOld();

    media::MediaLibrary& library_;
    Graphics& graphics_;
    std::function<void()> wake_;
    Progress ending_;  // cancelled when the threads must stop

    std::mutex mutex_;  // of everything below
    std::condition_variable wished_;
    std::vector<Wish> thumbnailWishes_;
    std::vector<timeline::Asset> waveformWishes_;
    struct Thumbnail {
        std::shared_ptr<const Pixels> pixels;  // null while it is being made, or when it cannot be
        uint64_t lastUse = 0;
    };
    std::map<Moment, Thumbnail> thumbnails_;
    std::map<timeline::AssetId, std::shared_ptr<const audio::Waveform>> waveforms_;
    uint64_t use_ = 0;
    std::thread thumbnailThread_, waveformThread_;
};

}  // namespace claquete::engine
