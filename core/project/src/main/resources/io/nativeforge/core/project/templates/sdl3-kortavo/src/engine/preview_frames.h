#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "media/frame_provider.h"
#include "media/media_library.h"
#include "render/frame_plan.h"

namespace kortavo::engine {

// Pictures for the preview, which never waits: each clip on the screen has a thread that decodes, and drawing takes the
// newest picture there is. Clips that come next are opened ahead, so cuts play without a stop.
//
// A clip whose file is open already, for a clip that is no longer seen, takes that decoder over. So a video cut into a
// hundred pieces needs two decoders and not a hundred, and the picture stays when a clip is split.
class PreviewFrames final : public media::FrameProvider {
public:
    // `wake` is called from the threads when a picture has arrived.
    // `fileOf` says which file to read an asset from, when it is not its own.
    using FileOf = std::function<std::string(const timeline::Asset&)>;
    PreviewFrames(media::MediaLibrary& library, std::function<void()> wake, FileOf fileOf = {})
        : library_(library), wake_(std::move(wake)), fileOf_(std::move(fileOf)), closer_(wake_) {}

    // What the next frame shows, and what soon will be needed.
    void request(const timeline::Project& project, const render::FramePlan& now, const std::vector<render::NeededFrame>& soon);
    media::FramePtr frame(timeline::ClipId clip, timeline::AssetId asset, Micros time) override;
    // False while a picture that was asked for has not arrived.
    bool settled() const;
    // While the movie plays, a decoder that cannot keep up shows how far it is. Otherwise nobody wants to see its way: it
    // would look as if the movie played on by itself.
    void setPlaying(bool playing) { playing_ = playing; }
    // Closes everything, and waits until the decoders are free.
    void forgetAll();

private:
    // One file being decoded. The thread works on the latest wish and skips those it had no time for.
    class Stream {
    public:
        // `first`: what to show until there is something better.
        Stream(media::MediaLibrary& library, const timeline::Asset& asset, const std::function<void()>& wake, media::FramePtr first);
        ~Stream();

        // `moves`: the movie plays, and pictures on the way to `time` are better than none.
        void wish(Micros time, bool moves);
        Micros wished() const;
        media::FramePtr newest() const;
        bool settled() const;

        timeline::AssetId asset;
        std::string path;
        uint64_t lastUse = 0;

    private:
        void work(media::MediaLibrary& library, timeline::Asset asset, const std::function<void()>& wake);

        mutable std::mutex mutex_;
        std::condition_variable changed_;
        Micros wish_ = -1, done_ = -1;    // done_: the last wish that was worked on
        bool moves_ = false;
        bool rough_ = false;              // the newest is only on the way to it
        std::atomic<bool> hurry_{false};  // what is being decoded is no longer wanted
        media::FramePtr newest_;
        bool ends_ = false;
        std::thread thread_;
    };

    // Ends streams on a thread of its own: closing a decoder can take longer than a frame.
    class Closer {
    public:
        explicit Closer(std::function<void()> wake);
        ~Closer();
        void close(std::unique_ptr<Stream> stream);
        size_t pending() const;
        void waitUntilDone();

    private:
        void work();

        std::function<void()> wake_;
        mutable std::mutex mutex_;
        std::condition_variable changed_;
        std::vector<std::unique_ptr<Stream>> streams_;
        size_t pending_ = 0;
        bool ends_ = false;
        std::thread thread_;
    };

    using Streams = std::map<timeline::ClipId, std::unique_ptr<Stream>>;

    void ask(const timeline::Project& project, const render::NeededFrame& needed, bool isShown);
    // One that no clip in `wanted_` needs, with the file open near `time`.
    Streams::iterator spareFor(const timeline::Asset& file, Micros time);
    void closeIdle(size_t keep);

    media::MediaLibrary& library_;
    std::function<void()> wake_;
    FileOf fileOf_;
    Closer closer_;
    Streams streams_;
    std::set<timeline::ClipId> wanted_;  // by the last request
    bool playing_ = false;
    bool waiting_ = false;               // for a decoder to be free
    uint64_t use_ = 0;
};

}  // namespace kortavo::engine
