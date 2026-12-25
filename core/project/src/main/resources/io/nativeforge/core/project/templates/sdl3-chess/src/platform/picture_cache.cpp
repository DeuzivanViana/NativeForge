#include "platform/picture_cache.h"

#include <SDL3_image/SDL_image.h>

#include <string>

#include "platform/vector_art.h"

namespace nightfile::platform {

SDL_Texture* PictureCache::piece(chess::Piece piece, int size) {
    TextureHandle& texture = pieces_[{piece.color, piece.kind, size}];
    if (!texture) texture = render(svgOf(piece), size);
    return texture.get();
}

SDL_Texture* PictureCache::icon(ui::Icon icon, int size) {
    TextureHandle& texture = icons_[{icon, size}];
    if (!texture) texture = render(svgOf(icon), size);
    return texture.get();
}

TextureHandle PictureCache::render(const std::string& svg, int size) const {
    SDL_IOStream* source = SDL_IOFromConstMem(svg.data(), svg.size());
    if (source == nullptr) return nullptr;
    const SurfaceHandle surface(IMG_LoadSizedSVG_IO(source, size, size));
    SDL_CloseIO(source);
    if (!surface) {
        SDL_Log("Could not draw a picture: %s", SDL_GetError());
        return nullptr;
    }
    return TextureHandle(SDL_CreateTextureFromSurface(renderer_, surface.get()));
}

}  // namespace nightfile::platform
