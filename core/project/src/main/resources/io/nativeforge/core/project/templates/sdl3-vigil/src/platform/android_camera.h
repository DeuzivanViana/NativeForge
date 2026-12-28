// The phone's camera through the NDK's Camera2 API, with two outputs at once: small pictures to look at, and the encoder.
//
//   ACameraManager -> ACameraDevice -> ACameraCaptureSession -> AImageReader  -> nextFrame()
//                                                            -> VideoEncoder  -> drainVideo()
//
// The API reports through callbacks on its own threads. They only set `lost_`; everything else happens on the caller's.
#pragma once

#ifdef __ANDROID__

#include <camera/NdkCameraManager.h>
#include <media/NdkImageReader.h>

#include <atomic>
#include <memory>
#include <string>

#include "platform/video_encoder.h"
#include "watch/camera.h"

namespace vigil::platform {

class AndroidCamera final : public watch::Camera {
public:
    AndroidCamera();
    ~AndroidCamera() override;

    bool start(const watch::CameraRequest& request) override;
    void stop() override;
    bool isWorking() const override { return !lost_; }
    bool nextFrame(watch::CameraFrame& frame) override;
    void drainVideo(const std::function<void(media::VideoSample)>& take) override;
    const media::VideoFormat& videoFormat() const override;
    std::string description() const override { return description_; }

private:
    // What the session needs for one place the pictures go to.
    struct Output {
        ACaptureSessionOutput* output = nullptr;
        ACameraOutputTarget* target = nullptr;
    };
    struct Choice;

    bool open(const watch::CameraRequest& request);
    bool openSession(bool withVideo);
    void closeSession();
    bool addOutput(ANativeWindow* window, Output& output);
    void setUpRequest();
    void releaseImage();

    ACameraManager* manager_ = nullptr;
    ACameraDevice* device_ = nullptr;
    AImageReader* reader_ = nullptr;
    std::unique_ptr<VideoEncoder> encoder_;
    ACaptureSessionOutputContainer* outputs_ = nullptr;
    Output pictures_, video_;
    ACaptureRequest* request_ = nullptr;
    ACameraCaptureSession* session_ = nullptr;
    AImage* image_ = nullptr;  // the one nextFrame() gave out

    std::unique_ptr<Choice> choice_;
    media::Rotation rotation_ = 0;
    std::string description_;
    std::atomic<bool> lost_{true};
};

}  // namespace vigil::platform

#endif
