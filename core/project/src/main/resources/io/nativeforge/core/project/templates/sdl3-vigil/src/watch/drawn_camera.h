// A drawn room where somebody walks by, a lamp goes on and a hand covers the lens, over and over. It takes the place of the
// camera on a computer, on an emulator and in the tests. It has no video, so its recordings are pictures.
#pragma once

#include <vector>

#include "watch/camera.h"

namespace vigil::watch {

class DrawnCamera final : public Camera {
public:
    static constexpr int kWidth = 640, kHeight = 480;

    bool start(const CameraRequest& request) override;
    void stop() override { working_ = false; }
    bool isWorking() const override { return working_; }
    bool nextFrame(CameraFrame& frame) override;
    void drainVideo(const std::function<void(media::VideoSample)>&) override {}
    const media::VideoFormat& videoFormat() const override { return format_; }
    std::string description() const override { return "a drawn scene"; }

    media::YuvImage image() const;
    // Draws the scene as it is `milliseconds` after its start.
    void draw(int64_t milliseconds);

private:
    void drawBox(int left, int top, int right, int bottom, uint8_t y, uint8_t u, uint8_t v);
    void drawPerson(int x, int64_t time);

    bool working_ = false;
    int64_t started_ = 0, next_ = 0;
    media::VideoFormat format_;
    std::vector<uint8_t> room_;    // luma of the empty room
    std::vector<uint8_t> pixels_;  // Y, then U, then V
    uint32_t noise_ = 1;
};

}  // namespace vigil::watch
