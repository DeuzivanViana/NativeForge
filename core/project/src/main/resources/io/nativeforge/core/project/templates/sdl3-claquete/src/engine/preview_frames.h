#pragma once

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "media/frame_provider.h"
#include "media/media_library.h"
#include "render/frame_plan.h"

namespace claquete::engine {

// Pictures for the preview, which never waits: each clip on the screen has a thread that decodes, and drawing takes the
// newest picture there is. Clips that come next are opened ahead, so cuts play without a stop.
class PreviewFrames final : public media::FrameProvider {
public:
    // `wake` is called from the threads when a picture has arrived.
    PreviewFrames(media::MediaLibrary& library, std::function<void()> wake) : library_(library), wake_(std::move(wake)) {}

    // What the next frame shows, and what soon will be needed.
    void request(const timeline::Project& project, const render::FramePlan& now, const std::vector<render::NeededFrame>& soon);
    media::FramePtr frame(timeline::ClipId clip, timeline::AssetId asset, Micros time) override;
    // False while a picture that was asked for has not arrived.
    bool settled() const;
    void forgetAll() { streams_.clear(); }

private:
    // One file being decoded. The thread works on the latest wish and skips those it had no time for.
    class Stream {
    public:
        Stream(media::MediaLibrary& library, const timeline::Asset& asset, const std::function<void()>& wake);
        ~Stream();

        void wish(Micros time);
        media::FramePtr newest() const;
        bool settled() const;

        timeline::AssetId asset;
        uint64_t lastUse = 0;

    private:
        void work(media::MediaLibrary& library, timeline::Asset asset, const std::function<void()>& wake);

        mutable std::mutex mutex_;
        std::condition_variable changed_;
        Micros wish_ = -1, done_ = -1;
        media::FramePtr newest_;
        bool ends_ = false;
        std::thread thread_;
    };

    void ask(const timeline::Project& project, const render::NeededFrame& needed);

    media::MediaLibrary& library_;
    std::function<void()> wake_;
    std::map<timeline::ClipId, std::unique_ptr<Stream>> streams_;
    uint64_t use_ = 0;
};

}  // namespace claquete::engine
