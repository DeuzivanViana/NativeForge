#pragma once

#include <memory>

#include "base/pixels.h"
#include "base/time.h"

namespace claquete::media {

// A picture on its way to the GPU: of a file, or a frame of a video. Either it has its pixels, or it lies in a buffer of
// the phone's video hardware, which the GPU reads where it is.
class Frame {
public:
    virtual ~Frame() = default;

    int width = 0, height = 0;  // as stored; quarter turns are left to who draws it
    int rotation = 0;           // clockwise degrees to turn it by: 0, 90, 180 or 270
    Micros time = 0;

    int shownWidth() const { return rotation % 180 == 0 ? width : height; }
    int shownHeight() const { return rotation % 180 == 0 ? height : width; }

    // One of the two is there.
    virtual const Pixels* pixels() const { return nullptr; }
    virtual void* hardwareBuffer() const { return nullptr; }  // an AHardwareBuffer
    // The part of the buffer the picture fills, from 0 to 1: decoders round sizes up.
    float usedWidth = 1, usedHeight = 1;
};

using FramePtr = std::shared_ptr<const Frame>;

class PixelFrame final : public Frame {
public:
    explicit PixelFrame(Pixels pixels) : pixels_(std::move(pixels)) {
        width = pixels_.width;
        height = pixels_.height;
    }
    const Pixels* pixels() const override { return &pixels_; }

private:
    Pixels pixels_;
};

}  // namespace claquete::media
