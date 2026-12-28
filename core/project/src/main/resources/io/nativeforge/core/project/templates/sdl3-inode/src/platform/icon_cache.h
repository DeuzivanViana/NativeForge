#pragma once

#include <map>
#include <utility>

#include "platform/sdl_handles.h"
#include "ui/icon.h"

namespace inode::platform {

// Textures of the icons at the sizes they are drawn, so they are never scaled.
class IconCache {
public:
    explicit IconCache(SDL_Renderer* renderer) : renderer_(renderer) {}
    SDL_Texture* icon(ui::Icon icon, int size);

private:
    SDL_Renderer* renderer_;
    std::map<std::pair<ui::Icon, int>, TextureHandle> textures_;
};

}  // namespace inode::platform
