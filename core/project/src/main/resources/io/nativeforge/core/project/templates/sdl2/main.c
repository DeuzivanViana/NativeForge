#include <SDL.h>
#include <math.h>

// SDL 2 with its 2D renderer. SDL.h renames main() to SDL_main, which SDL's activity calls.
int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("@PROJECT_NAME@", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                          0, 0, SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer == NULL) {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
        return 1;
    }

    float targetX = -1, targetY = -1;
    int running = 1;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            if (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION) {
                // Finger positions are 0..1 across the window.
                int w = 0, h = 0;
                SDL_GetRendererOutputSize(renderer, &w, &h);
                targetX = event.tfinger.x * w;
                targetY = event.tfinger.y * h;
            }
        }

        int width = 0, height = 0;
        SDL_GetRendererOutputSize(renderer, &width, &height);
        const float t = SDL_GetTicks() / 1000.0f;
        float x = targetX >= 0 ? targetX : width / 2 + cosf(t) * width / 3;
        float y = targetY >= 0 ? targetY : height / 2 + sinf(t) * height / 4;

        SDL_SetRenderDrawColor(renderer, 24, 26, 33, 255);
        SDL_RenderClear(renderer);
        /* A box 1/6 of the screen's short side, the same share on every phone. */
        const int side = SDL_min(width, height) / 6;
        SDL_Rect box = {(int)x - side / 2, (int)y - side / 2, side, side};
        SDL_SetRenderDrawColor(renderer, 97, 175, 239, 255);
        SDL_RenderFillRect(renderer, &box);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
