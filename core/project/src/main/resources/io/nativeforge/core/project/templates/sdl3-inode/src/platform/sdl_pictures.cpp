#include "platform/sdl_pictures.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>

namespace inode::platform {
namespace {

constexpr Sint64 kUsualTextureLimit = 4096;
constexpr int kFinestStep = 4;  // how many times larger than a thumbnail a photo is before the last halves

class SdlPicture final : public ui::Picture {
public:
    SdlPicture(SDL_Renderer* renderer, TextureHandle texture) : renderer_(renderer), texture_(std::move(texture)) {}

    void draw(const ui::Rect& rect, bool smooth) const override {
        SDL_SetTextureScaleMode(texture_.get(), smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        const SDL_FRect target{rect.x, rect.y, rect.w, rect.h};
        SDL_RenderTexture(renderer_, texture_.get(), nullptr, &target);
    }

private:
    SDL_Renderer* renderer_;
    TextureHandle texture_;
};

// Graphics chips limit how large a texture can be: larger photos are scaled down.
SurfaceHandle fitted(SurfaceHandle surface, int limit) {
    const int longest = std::max(surface->w, surface->h);
    if (longest <= limit) return surface;
    const double scale = static_cast<double>(limit) / longest;
    const auto scaled = [scale](int length) { return std::max(1, static_cast<int>(length * scale)); };
    return SurfaceHandle(SDL_ScaleSurface(surface.get(), scaled(surface->w), scaled(surface->h), SDL_SCALEMODE_LINEAR));
}

// How much of a pixel is inside a square with round corners, from 0 to 1.
float coverage(int x, int y, int side, float radius) {
    const auto intoCorner = [side, radius](int at) {
        const float middle = static_cast<float>(at) + 0.5f;
        return std::max({radius - middle, middle - (static_cast<float>(side) - radius), 0.0f});
    };
    return std::clamp(radius - std::hypot(intoCorner(x), intoCorner(y)) + 0.5f, 0.0f, 1.0f);
}

void roundCorners(ui::Pixels& square, float radius) {
    for (int y = 0; y < square.height; y++) {
        for (int x = 0; x < square.width; x++) {
            uint8_t& alpha = square.rgba[static_cast<size_t>(y * square.width + x) * 4 + 3];
            alpha = static_cast<uint8_t>(static_cast<float>(alpha) * coverage(x, y, square.width, radius));
        }
    }
}

}  // namespace

std::unique_ptr<ui::Picture> SdlPictures::load(const std::string& path, Status& status) {
    SurfaceHandle surface(IMG_Load(path.c_str()));
    if (!surface) {
        status = Status::failure(std::string("Cannot decode this picture: ") + SDL_GetError());
        return nullptr;
    }
    const int width = surface->w, height = surface->h;
    const SDL_PropertiesID properties = SDL_GetRendererProperties(renderer_);
    const Sint64 limit = SDL_GetNumberProperty(properties, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, kUsualTextureLimit);
    surface = fitted(std::move(surface), static_cast<int>(limit > 0 ? limit : kUsualTextureLimit));
    TextureHandle texture(surface ? SDL_CreateTextureFromSurface(renderer_, surface.get()) : nullptr);
    if (!texture) {
        status = Status::failure(std::string("Cannot show this picture: ") + SDL_GetError());
        return nullptr;
    }
    auto picture = std::make_unique<SdlPicture>(renderer_, std::move(texture));
    picture->width = width;
    picture->height = height;
    return picture;
}

ui::Pixels SdlPictures::decodeSquare(const std::string& path, int side, float radius) const {
    const SurfaceHandle whole(IMG_Load(path.c_str()));
    if (!whole || side <= 0) return {};
    const int shortest = std::min(whole->w, whole->h);
    const SDL_Rect middle{(whole->w - shortest) / 2, (whole->h - shortest) / 2, shortest, shortest};
    // Large photos shrink in two steps: a coarse one that is quick, then halves, which count every pixel that is left.
    int size = side;
    while (size * 2 <= shortest && size < side * kFinestStep) size *= 2;
    SurfaceHandle square(SDL_CreateSurface(size, size, SDL_PIXELFORMAT_RGBA32));
    SDL_SetSurfaceBlendMode(whole.get(), SDL_BLENDMODE_NONE);
    if (!square || !SDL_BlitSurfaceScaled(whole.get(), &middle, square.get(), nullptr, SDL_SCALEMODE_LINEAR)) return {};
    for (; square && size > side; size /= 2) square.reset(SDL_ScaleSurface(square.get(), size / 2, size / 2, SDL_SCALEMODE_LINEAR));
    if (!square) return {};

    ui::Pixels pixels{side, side, {}};
    const size_t rowBytes = static_cast<size_t>(side) * 4;
    pixels.rgba.reserve(rowBytes * static_cast<size_t>(side));
    for (int y = 0; y < side; y++) {
        const auto* row = static_cast<const uint8_t*>(square->pixels) + y * square->pitch;
        pixels.rgba.insert(pixels.rgba.end(), row, row + rowBytes);
    }
    roundCorners(pixels, std::min(radius, static_cast<float>(side) / 2));
    return pixels;
}

std::unique_ptr<ui::Picture> SdlPictures::upload(const ui::Pixels& pixels) {
    TextureHandle texture(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, pixels.width, pixels.height));
    if (!texture || !SDL_UpdateTexture(texture.get(), nullptr, pixels.rgba.data(), pixels.width * 4)) return nullptr;
    auto picture = std::make_unique<SdlPicture>(renderer_, std::move(texture));
    picture->width = pixels.width;
    picture->height = pixels.height;
    return picture;
}

}  // namespace inode::platform
