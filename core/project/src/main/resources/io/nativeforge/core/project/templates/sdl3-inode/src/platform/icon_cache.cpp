#include "platform/icon_cache.h"

#include <SDL3_image/SDL_image.h>

#include "platform/icon_art.h"

namespace inode::platform {

SDL_Texture* IconCache::icon(ui::Icon icon, int size) {
    const auto [slot, isNew] = textures_.try_emplace({icon, size});
    if (isNew) {
        const std::string svg = svgOf(icon);
        SDL_IOStream* source = SDL_IOFromConstMem(svg.data(), svg.size());
        const SurfaceHandle surface(source != nullptr ? IMG_LoadSizedSVG_IO(source, size, size) : nullptr);
        if (source != nullptr) SDL_CloseIO(source);
        if (surface) slot->second.reset(SDL_CreateTextureFromSurface(renderer_, surface.get()));
        else SDL_Log("Could not draw an icon: %s", SDL_GetError());
    }
    return slot->second.get();
}

}  // namespace inode::platform
