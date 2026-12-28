// Where pictures come from. The rest of the program does not know that it is a phone: another kind of camera, such as one on
// the ESP32, is another class like this.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "media/picture.h"
#include "media/video.h"

namespace vigil::watch {

struct CameraRequest {
    bool front = false;
    media::Size videoSize{1280, 720};
    int videoBitsPerSecond = 2'500'000;
    int deviceTurn = 0;  // how far the phone is turned to its left from upright: 0, 90, 180 or 270

    bool operator==(const CameraRequest&) const = default;
};

struct CameraFrame {
    media::YuvImage image;
    media::Rotation rotation = 0;
};

// All calls come from one thread.
class Camera {
public:
    virtual ~Camera() = default;

    // Starts, or starts again with something else. False when there is no camera or no permission yet.
    virtual bool start(const CameraRequest& request) = 0;
    virtual void stop() = 0;
    // False when another program took it, or it broke. start() may bring it back.
    virtual bool isWorking() const = 0;

    // The newest picture, if there is one since the last call. It is valid until the next one.
    virtual bool nextFrame(CameraFrame& frame) = 0;
    // The compressed video since the last call.
    virtual void drainVideo(const std::function<void(media::VideoSample)>& take) = 0;
    // Unknown (see isKnown) while there is no video, and always for a camera without an encoder.
    virtual const media::VideoFormat& videoFormat() const = 0;

    // For people: "Camera2, 1280x720".
    virtual std::string description() const = 0;
};

}  // namespace vigil::watch
