// Strata: SDL3 window, OpenGL ES 3 context and Dear ImGui, then the frame loop.
//
// The loop sleeps in SDL_WaitEventTimeout() while nothing moves, so an idle workbench uses no
// CPU; it draws continuously only while a query runs, a list slides or a message is shown.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES3/gl3.h>

#include "app.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

int main(int, char*[]) {
    // Back arrives as a key instead of closing the activity: it leaves dialogs and screens first.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* window = SDL_CreateWindow("@PROJECT_NAME@", 0, 0,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, context);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no imgui.ini next to the program
    io.ConfigInputTrickleEventQueue = true;  // a quick tap is a press and a release on two frames

    strata::App app;
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0) scale = 1.0f;
    strata::setupStyle(app, scale);
    ImGui_ImplSDL3_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 300 es");
    strata::loadLists(app);
    strata::platform::beginStorageAccess();

    bool running = true;
    int busyFrames = 3;  // frames to draw after the last event, so ImGui settles hover and release
    while (running) {
        SDL_Event event;
        bool animating = busyFrames > 0 || strata::queryRunning(app) || ImGui::GetTime() < app.toastUntil ||
                         ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
                         (app.checking.valid() && app.checking.wait_for(std::chrono::seconds(0)) != std::future_status::ready);
        if (SDL_WaitEventTimeout(&event, animating ? 16 : 500)) {
            do {
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_AC_BACK) {
                    if (!strata::handleBack(app)) running = false;
                    continue;
                }
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_TERMINATING) running = false;
                if (event.type == SDL_EVENT_DID_ENTER_FOREGROUND) strata::platform::refreshStorageAccess();
            } while (SDL_PollEvent(&event));
            busyFrames = 12;  // a fling keeps going for a moment after the finger lifts
        } else if (busyFrames > 0) {
            busyFrames--;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        strata::drawApp(app);
        ImGui::Render();
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(0.043f, 0.051f, 0.067f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    strata::closeDatabase(app);  // stops a running query before the connection goes
    if (app.checking.valid()) app.checking.wait();
    strata::saveLists(app);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
