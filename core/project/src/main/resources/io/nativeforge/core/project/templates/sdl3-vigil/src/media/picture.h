// Camera frames and what is made from them.
#pragma once

#include <cstdint>
#include <vector>

namespace vigil::media {

// A YUV 4:2:0 frame as cameras deliver it. U and V may be separate (chromaStep 1) or interleaved (2), and rows may be
// longer than the picture: it depends on the phone. The pixels belong to the camera.
struct YuvImage {
    const uint8_t* y = nullptr;
    const uint8_t* u = nullptr;
    const uint8_t* v = nullptr;
    int width = 0, height = 0;
    int lumaStride = 0, chromaStride = 0;  // bytes from one row to the next
    int chromaStep = 1;                    // bytes from one U to the next

    explicit operator bool() const { return y != nullptr; }
};

// The clockwise turn that puts a frame upright: 0, 90, 180 or 270.
using Rotation = int;

struct Size {
    int width = 0, height = 0;
    bool operator==(const Size&) const = default;
};

struct GrayPicture {
    Size size;
    std::vector<uint8_t> pixels;
};

struct RgbPicture {
    Size size;
    std::vector<uint8_t> pixels;  // 3 bytes each
};

// The size of `image` upright, made to fit in `longSide` x `shortSide` without stretching, with even sides.
Size uprightSize(const YuvImage& image, Rotation rotation, int longSide, int shortSide);

// The frame upright and smaller. Each gray pixel is an average of the ones it covers, which takes noise away; the detector
// depends on it. The colored one is for people and takes the nearest pixel.
GrayPicture toGray(const YuvImage& image, Rotation rotation, Size size);
RgbPicture toRgb(const YuvImage& image, Rotation rotation, Size size);

std::vector<uint8_t> toJpeg(const RgbPicture& picture, int quality);
std::vector<uint8_t> toJpeg(const GrayPicture& picture, int quality);

}  // namespace vigil::media
