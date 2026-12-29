#include "platform/image_files.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cstring>

#include "base/files.h"
#include "media/exif.h"
#include "platform/sdl_handles.h"

namespace claquete::platform {
namespace {

constexpr int kLargestSide = 3072;

}  // namespace

media::FramePtr loadImage(const std::string& path) {
    const auto file = files::read(path);
    if (!file) return nullptr;
    SurfaceHandle surface(IMG_Load_IO(SDL_IOFromConstMem(file->data(), file->size()), true));
    if (!surface) return nullptr;
    const float scale = static_cast<float>(kLargestSide) / static_cast<float>(std::max(surface->w, surface->h));
    if (scale < 1) {
        const auto side = [scale](int length) { return std::max(1, static_cast<int>(static_cast<float>(length) * scale)); };
        SurfaceHandle smaller(SDL_ScaleSurface(surface.get(), side(surface->w), side(surface->h), SDL_SCALEMODE_LINEAR));
        if (smaller) surface = std::move(smaller);
    }
    surface.reset(SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGBA32));
    if (!surface) return nullptr;
    Pixels pixels = Pixels::blank(surface->w, surface->h);
    for (int y = 0; y < surface->h; y++) {
        std::memcpy(pixels.at(0, y), static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch, static_cast<size_t>(surface->w) * 4);
    }
    auto frame = std::make_shared<media::PixelFrame>(std::move(pixels));
    frame->rotation = media::exifRotation(reinterpret_cast<const uint8_t*>(file->data()), file->size());
    return frame;
}

Status savePng(const Pixels& pixels, const std::string& path) {
    if (pixels.empty()) return Status::failure("There is no picture to save");
    const SurfaceHandle surface(SDL_CreateSurfaceFrom(pixels.width, pixels.height, SDL_PIXELFORMAT_RGBA32, const_cast<uint8_t*>(pixels.rgba.data()), pixels.width * 4));
    if (!surface || !IMG_SavePNG(surface.get(), path.c_str())) return Status::failure("The picture could not be saved");
    return Status::success();
}

}  // namespace claquete::platform
