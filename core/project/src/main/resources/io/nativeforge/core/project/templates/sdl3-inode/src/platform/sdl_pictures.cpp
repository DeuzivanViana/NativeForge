#include "platform/sdl_pictures.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>

namespace inode::platform {
namespace {

constexpr Sint64 kUsualTextureLimit = 4096;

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

}  // namespace inode::platform
