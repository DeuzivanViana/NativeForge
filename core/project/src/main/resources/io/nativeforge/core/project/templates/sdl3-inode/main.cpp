// Inode: an expert file manager. SDL setup and the event loop; everything else is in App.
//
// The loop sleeps in SDL_WaitEventTimeout() while nothing happens, so an idle file manager
// uses no CPU; it draws every frame only while something moves (a fling, a job, a toast).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>

#include "app.h"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    // Back arrives as SDLK_AC_BACK instead of closing the activity: it leaves dialogs, viewers
    // and folders first, and the app only on a second press.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    if (!TTF_Init()) SDL_Log("TTF_Init failed: %s", SDL_GetError());
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    {
        inode::App app(window, renderer);
        app.start();
        while (app.running()) {
            SDL_Event event;
            if (SDL_WaitEventTimeout(&event, app.animating() ? 8 : 1000)) {
                app.handle(event);
                while (app.running() && SDL_PollEvent(&event)) app.handle(event);
            }
            app.update();
            app.draw();
        }
    }  // the App (fonts, textures, a running job) goes before the renderer

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
