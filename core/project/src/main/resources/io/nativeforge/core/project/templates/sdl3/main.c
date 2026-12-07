#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <math.h>
#include <stdbool.h>

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window* window = NULL;
    SDL_Renderer* renderer = NULL;
    SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN, &window, &renderer);

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running = false;
        }

        int width = 0, height = 0;
        SDL_GetRenderOutputSize(renderer, &width, &height);
        const float t = SDL_GetTicks() / 1000.0f;

        SDL_SetRenderDrawColor(renderer, 24, 26, 33, 255);
        SDL_RenderClear(renderer);

        /* A box 1/6 of the screen's short side, the same share on every phone. */
        const float side = SDL_min(width, height) / 6.0f;
        SDL_FRect box = {width / 2 + cosf(t) * width / 3 - side / 2,
                         height / 2 + sinf(t) * height / 4 - side / 2, side, side};
        SDL_SetRenderDrawColor(renderer, 198, 120, 221, 255);
        SDL_RenderFillRect(renderer, &box);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
