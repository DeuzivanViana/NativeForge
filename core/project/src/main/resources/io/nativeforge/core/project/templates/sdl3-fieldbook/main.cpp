// @PROJECT_NAME@: a field journal. Notes are dictated or typed, stamped with the place and time,
// read aloud, given photos, pinned as notifications and locked with a fingerprint.
//
// It shows how a C++ program uses Android's own services through the android-bridge library
// (<nf/android.hpp>): there is no Java or JNI code in this project. Look at app.cpp: a request
// such as nf::dialog::input(kWrite, ...) returns at once, and the answer arrives in
// App::answered() as an event with the same number.
//
//   main.cpp     window and main loop          journal.cpp  the notes and their file
//   app.cpp      screens and Android services  photo.cpp    pictures
//   ui.cpp       drawing, text and touch
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <nf/android.hpp>

#include "app.h"
#include "ui.h"

// SDL stops the main loop when another app comes to the front; a watch still hears about it in time.
static bool SDLCALL onLifecycle(void* data, SDL_Event* event) {
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) static_cast<App*>(data)->sentToBackground();
    return true;
}

int main(int, char**) {
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // Back closes a note first
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) {
        SDL_Log("Could not start: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Fieldbook", 420, 860, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_Log("Could not open the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    if (!ui::init(renderer, SDL_GetWindowDisplayScale(window))) {
        SDL_Log("No font could be opened: %s", SDL_GetError());
        return 1;
    }
    ui::setTheme(nf::device::darkTheme());

    const char* storage = SDL_GetAndroidInternalStoragePath();
    {
        App app(window, renderer, std::string(storage != nullptr ? storage : ".") + "/fieldbook");
        SDL_AddEventWatch(onLifecycle, &app);
        bool running = true;
        while (running) {
            // Nothing moves most of the time: wait for a finger, looking for Android's answers in between.
            SDL_Event event;
            bool more = SDL_WaitEventTimeout(&event, app.busy() ? 8 : 60);
            for (; more; more = SDL_PollEvent(&event)) {
                ui::handle(event);
                if (event.type == SDL_EVENT_QUIT) running = false;
                if (event.type == SDL_EVENT_DID_ENTER_FOREGROUND) app.broughtBack();
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_AC_BACK && !app.back()) running = false;
            }
            app.update();
            app.draw();
        }
        SDL_RemoveEventWatch(onLifecycle, &app);
    }

    ui::quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
