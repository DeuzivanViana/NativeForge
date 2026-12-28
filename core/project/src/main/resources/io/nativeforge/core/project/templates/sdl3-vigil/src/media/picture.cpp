#include "media/picture.h"

#include <algorithm>
#include <cmath>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include <stb_image_write.h>
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace vigil::media {
namespace {

// Walks over the camera's frame in the order of the upright picture.
struct Walk {
    int startX = 0, startY = 0;
    int acrossX = 1, acrossY = 0;  // one upright pixel to the right
    int downX = 0, downY = 1;      // one upright pixel down
    Size size;                     // of the upright frame

    Walk(const YuvImage& image, Rotation rotation) {
        const int lastX = image.width - 1, lastY = image.height - 1;
        size = {image.width, image.height};
        if (rotation == 90) *this = {0, lastY, 0, -1, 1, 0, {image.height, image.width}};
        if (rotation == 180) *this = {lastX, lastY, -1, 0, 0, -1, {image.width, image.height}};
        if (rotation == 270) *this = {lastX, 0, 0, 1, -1, 0, {image.height, image.width}};
    }
    int x(int across, int down) const { return startX + across * acrossX + down * downX; }
    int y(int across, int down) const { return startY + across * acrossY + down * downY; }

private:
    Walk(int x, int y, int ax, int ay, int dx, int dy, Size upright)
        : startX(x), startY(y), acrossX(ax), acrossY(ay), downX(dx), downY(dy), size(upright) {}
};

uint8_t toByte(int value) { return static_cast<uint8_t>(std::clamp(value, 0, 255)); }

void append(void* to, void* data, int size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    auto& out = *static_cast<std::vector<uint8_t>*>(to);
    out.insert(out.end(), bytes, bytes + size);
}

std::vector<uint8_t> writeJpeg(Size size, int channels, const std::vector<uint8_t>& pixels, int quality) {
    std::vector<uint8_t> jpeg;
    stbi_write_jpg_to_func(append, &jpeg, size.width, size.height, channels, pixels.data(), quality);
    return jpeg;
}

}  // namespace

Size uprightSize(const YuvImage& image, Rotation rotation, int longSide, int shortSide) {
    const auto wide = static_cast<float>(std::max(image.width, image.height)), narrow = static_cast<float>(std::min(image.width, image.height));
    const float scale = std::min({static_cast<float>(longSide) / wide, static_cast<float>(shortSide) / narrow, 1.0f});
    const auto even = [scale](int side) { return std::max(static_cast<int>(static_cast<float>(side) * scale + 0.5f) & ~1, 16); };
    const bool turned = rotation % 180 != 0;
    return {even(turned ? image.height : image.width), even(turned ? image.width : image.height)};
}

GrayPicture toGray(const YuvImage& image, Rotation rotation, Size size) {
    const Walk walk(image, rotation);
    GrayPicture out{size, std::vector<uint8_t>(static_cast<size_t>(size.width) * static_cast<size_t>(size.height))};
    const int stepX = walk.acrossX + walk.acrossY * image.lumaStride;
    const int stepY = walk.downX + walk.downY * image.lumaStride;
    uint8_t* pixel = out.pixels.data();
    for (int row = 0; row < size.height; row++) {
        const int top = row * walk.size.height / size.height, bottom = std::max((row + 1) * walk.size.height / size.height, top + 1);
        for (int column = 0; column < size.width; column++) {
            const int left = column * walk.size.width / size.width, right = std::max((column + 1) * walk.size.width / size.width, left + 1);
            const uint8_t* line = image.y + walk.y(left, top) * image.lumaStride + walk.x(left, top);
            int sum = 0;
            for (int y = top; y < bottom; y++, line += stepY) {
                const uint8_t* from = line;
                for (int x = left; x < right; x++, from += stepX) sum += *from;
            }
            *pixel++ = static_cast<uint8_t>(sum / ((bottom - top) * (right - left)));
        }
    }
    return out;
}

RgbPicture toRgb(const YuvImage& image, Rotation rotation, Size size) {
    const Walk walk(image, rotation);
    RgbPicture out{size, std::vector<uint8_t>(static_cast<size_t>(size.width) * static_cast<size_t>(size.height) * 3)};
    uint8_t* pixel = out.pixels.data();
    for (int row = 0; row < size.height; row++) {
        const int down = (2 * row + 1) * walk.size.height / (2 * size.height);
        for (int column = 0; column < size.width; column++) {
            const int across = (2 * column + 1) * walk.size.width / (2 * size.width);
            const int x = walk.x(across, down), y = walk.y(across, down);
            const int chroma = y / 2 * image.chromaStride + x / 2 * image.chromaStep;
            const int luma = image.y[y * image.lumaStride + x], u = image.u[chroma] - 128, v = image.v[chroma] - 128;
            // BT.601, in 1024ths.
            *pixel++ = toByte(luma + (1436 * v >> 10));
            *pixel++ = toByte(luma - ((352 * u + 731 * v) >> 10));
            *pixel++ = toByte(luma + (1815 * u >> 10));
        }
    }
    return out;
}

std::vector<uint8_t> toJpeg(const RgbPicture& picture, int quality) { return writeJpeg(picture.size, 3, picture.pixels, quality); }
std::vector<uint8_t> toJpeg(const GrayPicture& picture, int quality) { return writeJpeg(picture.size, 1, picture.pixels, quality); }

}  // namespace vigil::media
