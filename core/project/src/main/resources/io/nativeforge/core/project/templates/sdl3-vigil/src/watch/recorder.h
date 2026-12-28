// Turns alarms into recordings, from a few seconds before to a few seconds after.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "media/video.h"
#include "storage/clip_store.h"
#include "vision/watcher.h"

namespace vigil::watch {

class Recorder {
public:
    static constexpr int64_t kBefore = 4'000'000;    // microseconds of video from before the alarm
    static constexpr int64_t kLongest = 120'000;     // milliseconds; a longer event goes on in another recording

    explicit Recorder(storage::ClipStore& store) : store_(store) {}
    ~Recorder() { stop(); }
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    void addVideo(const media::VideoFormat& format, media::VideoSample sample);
    // `picture` is called when a recording begins, and again when more of what caused it can be seen. False when nothing
    // could be written.
    bool follow(const vision::Verdict& verdict, int64_t now, const std::function<std::vector<uint8_t>()>& picture);
    // Ends what is being recorded.
    void stop();
    // Before the camera starts again: its video does not fit to what came before.
    void restartVideo();

    bool isRecording() const { return clip_ != nullptr; }

private:
    bool begin(const vision::Alarm& alarm, int64_t now, const std::vector<uint8_t>& picture);
    bool improvePicture(const vision::Detection& seen, int64_t now, const std::function<std::vector<uint8_t>()>& picture);

    storage::ClipStore& store_;
    media::PreRoll before_{kBefore};
    std::unique_ptr<storage::ClipRecorder> clip_;
    media::VideoFormat format_;
    int64_t began_ = 0, pictured_ = 0;
    vision::Detection inPicture_;
    bool waitsForKey_ = false;  // a recording must begin with a key frame
};

}  // namespace vigil::watch
