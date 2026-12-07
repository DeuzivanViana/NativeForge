// Dear ImGui on SDL 3 with OpenGL ES 3. Tap the widgets; the demo window shows
// everything ImGui can do (ImGui::ShowDemoWindow is in imgui_demo.cpp).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES3/gl3.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

int main(int, char*[]) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* window = SDL_CreateWindow("@PROJECT_NAME@", 0, 0,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (context == nullptr) {
        SDL_Log("SDL_GL_CreateContext failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, context);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // Do not write imgui.ini next to the program.
    ImGui::StyleColorsDark();
    // Phones have dense screens: scale sizes and fonts by the display's content scale.
    const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui_ImplSDL3_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 300 es");

    bool showDemo = false;
    float speed = 1.0f;
    int clicks = 0;
    ImVec4 background(0.10f, 0.11f, 0.14f, 1.0f);
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) running = false;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(40 * scale, 60 * scale), ImGuiCond_FirstUseEver);
        ImGui::Begin("@PROJECT_NAME@");
        ImGui::Text("Hello from Dear ImGui %s", IMGUI_VERSION);
        ImGui::SliderFloat("Speed", &speed, 0.0f, 5.0f);
        ImGui::ColorEdit3("Background", &background.x);
        if (ImGui::Button("Tap me")) clicks++;
        ImGui::SameLine();
        ImGui::Text("%d taps", clicks);
        ImGui::Checkbox("Show the demo window", &showDemo);
        ImGui::Text("%.0f FPS", io.Framerate);
        ImGui::End();
        if (showDemo) ImGui::ShowDemoWindow(&showDemo);

        ImGui::Render();
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        glViewport(0, 0, width, height);
        const float pulse = 0.5f + 0.5f * SDL_sinf(SDL_GetTicks() / 1000.0f * speed);
        glClearColor(background.x * pulse, background.y * pulse, background.z * pulse, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
