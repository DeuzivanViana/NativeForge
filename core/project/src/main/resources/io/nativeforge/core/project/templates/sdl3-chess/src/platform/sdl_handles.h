#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <memory>

/// Owners of SDL objects, which free them on their own.
namespace nightfile::platform {

template <auto destroy>
struct Deleter {
    template <typename Object>
    void operator()(Object* object) const {
        destroy(object);
    }
};

using WindowHandle = std::unique_ptr<SDL_Window, Deleter<SDL_DestroyWindow>>;
using RendererHandle = std::unique_ptr<SDL_Renderer, Deleter<SDL_DestroyRenderer>>;
using TextureHandle = std::unique_ptr<SDL_Texture, Deleter<SDL_DestroyTexture>>;
using SurfaceHandle = std::unique_ptr<SDL_Surface, Deleter<SDL_DestroySurface>>;
using AudioStreamHandle = std::unique_ptr<SDL_AudioStream, Deleter<SDL_DestroyAudioStream>>;
using FontHandle = std::unique_ptr<TTF_Font, Deleter<TTF_CloseFont>>;
using TextEngineHandle = std::unique_ptr<TTF_TextEngine, Deleter<TTF_DestroyRendererTextEngine>>;
using TextHandle = std::unique_ptr<TTF_Text, Deleter<TTF_DestroyText>>;

}  // namespace nightfile::platform
