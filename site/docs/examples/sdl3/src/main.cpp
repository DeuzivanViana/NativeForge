#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // only in the file that has main(): it renames it to SDL_main
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>

#include "paths.h"

#include <map>
#include <string>

int main(int, char*[]) {
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // Back arrives as the key SDLK_AC_BACK
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) {
        SDL_Log("Could not start: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Touches", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_Log("No window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    const float scale = SDL_GetWindowDisplayScale(window);  // pixels per dp, about 2.6 on many phones
    TTF_Font* font = TTF_OpenFont("/system/fonts/Roboto-Regular.ttf", 20 * scale);
    SDL_Texture* picture = IMG_LoadTexture(renderer, assetPath("assets/finger.png").c_str());  // may be missing
    std::map<SDL_FingerID, SDL_FPoint> fingers;

    bool running = true;
    while (running) {
        int width = 0, height = 0;
        SDL_GetCurrentRenderOutputSize(renderer, &width, &height);

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT: running = false; break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK) running = false;
                    break;
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:  // positions go from 0 to 1 across the window
                    fingers[event.tfinger.fingerID] = {event.tfinger.x * width, event.tfinger.y * height};
                    break;
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: fingers.erase(event.tfinger.fingerID); break;
                default: break;
            }
        }

        SDL_SetRenderDrawColor(renderer, 24, 26, 33, 255);
        SDL_RenderClear(renderer);
        for (const auto& [id, at] : fingers) {
            const float size = 72 * scale;
            const SDL_FRect box{at.x - size / 2, at.y - size / 2, size, size};
            SDL_SetRenderDrawColor(renderer, 97, 175, 239, 255);
            if (picture != nullptr) SDL_RenderTexture(renderer, picture, nullptr, &box);
            else SDL_RenderFillRect(renderer, &box);
        }
        if (font != nullptr) {
            // Simple, not fast: keep the texture when a text does not change every frame.
            const std::string text = "Fingers: " + std::to_string(fingers.size());
            SDL_Surface* surface = TTF_RenderText_Blended(font, text.c_str(), 0, SDL_Color{230, 230, 235, 255});
            SDL_Texture* label = SDL_CreateTextureFromSurface(renderer, surface);
            if (label != nullptr) {
                const SDL_FRect box{16 * scale, 40 * scale, static_cast<float>(label->w), static_cast<float>(label->h)};
                SDL_RenderTexture(renderer, label, nullptr, &box);
            }
            SDL_DestroyTexture(label);
            SDL_DestroySurface(surface);
        }
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyTexture(picture);
    if (font != nullptr) TTF_CloseFont(font);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
