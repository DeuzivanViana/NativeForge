// Owners of SDL objects, which free them on their own.
#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <memory>

namespace claquete::platform {

template <auto destroy>
struct Deleter {
    template <typename Object>
    void operator()(Object* object) const {
        destroy(object);
    }
};

using WindowHandle = std::unique_ptr<SDL_Window, Deleter<SDL_DestroyWindow>>;
using SurfaceHandle = std::unique_ptr<SDL_Surface, Deleter<SDL_DestroySurface>>;
using FontHandle = std::unique_ptr<TTF_Font, Deleter<TTF_CloseFont>>;
using AudioStreamHandle = std::unique_ptr<SDL_AudioStream, Deleter<SDL_DestroyAudioStream>>;
using StreamHandle = std::unique_ptr<SDL_IOStream, Deleter<SDL_CloseIO>>;

}  // namespace claquete::platform
