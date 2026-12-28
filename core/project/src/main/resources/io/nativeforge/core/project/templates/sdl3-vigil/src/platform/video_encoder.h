// The phone's H.264 encoder. The camera draws into its surface, so no picture passes through this program on its way.
#pragma once

#ifdef __ANDROID__

#include <media/NdkMediaCodec.h>

#include <functional>
#include <memory>

#include "media/video.h"
#include "watch/camera.h"

namespace vigil::platform {

class VideoEncoder {
public:
    // Null when the phone cannot do it.
    static std::unique_ptr<VideoEncoder> create(media::Size size, int bitsPerSecond, media::Rotation rotation);
    ~VideoEncoder();
    VideoEncoder(const VideoEncoder&) = delete;
    VideoEncoder& operator=(const VideoEncoder&) = delete;

    ANativeWindow* surface() const { return surface_; }
    void drain(const std::function<void(media::VideoSample)>& take);
    const media::VideoFormat& format() const { return format_; }

private:
    VideoEncoder() = default;

    AMediaCodec* codec_ = nullptr;
    ANativeWindow* surface_ = nullptr;
    bool started_ = false;
    media::VideoFormat format_;
};

}  // namespace vigil::platform

#endif
