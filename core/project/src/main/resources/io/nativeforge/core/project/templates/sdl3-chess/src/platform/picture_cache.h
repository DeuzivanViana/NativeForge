#pragma once

#include <map>
#include <tuple>

#include "chess/piece.h"
#include "platform/sdl_handles.h"
#include "ui/canvas.h"

namespace nightfile::platform {

/// Textures of the pieces and icons at the sizes they are drawn, so they are never scaled.
class PictureCache {
public:
    explicit PictureCache(SDL_Renderer* renderer) : renderer_(renderer) {}

    SDL_Texture* piece(chess::Piece piece, int size);
    SDL_Texture* icon(ui::Icon icon, int size);

private:
    TextureHandle render(const std::string& svg, int size) const;

    SDL_Renderer* renderer_;
    std::map<std::tuple<chess::Color, chess::PieceKind, int>, TextureHandle> pieces_;
    std::map<std::pair<ui::Icon, int>, TextureHandle> icons_;
};

}  // namespace nightfile::platform
