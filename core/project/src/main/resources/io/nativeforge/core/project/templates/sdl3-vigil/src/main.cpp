// Vigil: a security camera of a phone and an ESP32.
//
// This is the only file that knows every part of the program. It creates the concrete objects and hands them to the parts
// that need them, which only see interfaces. docs/ARCHITECTURE.md explains the rest.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <csignal>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

#include "platform/device.h"
#include "platform/sdl_window.h"
#include "station/station.h"
#include "ui/app.h"

using namespace vigil;

namespace {

// Private to the app: no other one can read it.
std::string dataFolder() {
    const std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("NativeForge", "Vigil"), SDL_free);
    return folder ? folder.get() : ".";
}

void askForCamera() {
#ifdef SDL_PLATFORM_ANDROID
    // The camera is tried again every two seconds, so nothing has to wait for the answer.
    SDL_RequestAndroidPermission("android.permission.CAMERA", [](void*, const char*, bool) {}, nullptr);
#endif
}

void runProgram() {
    const platform::SdlLibrary sdl;
    askForCamera();
    station::Station station(dataFolder(), platform::makeKeyVault(), platform::makeCamera());
    const std::unique_ptr<platform::Device> device = platform::makeDevice();
    ui::App app(station, *device);
    platform::SdlWindow window("@PROJECT_NAME@", {
        .onVisible = [&station](bool visible) { station.guard().pause(!visible); },
        .onTurned = [&station](int degrees) { station.guard().setDeviceTurn(degrees); },
    });
    window.run(app, *device);
}

}  // namespace

int main(int, char*[]) {
    // Writing to a connection that is over is an error to handle, not a reason to end.
    std::signal(SIGPIPE, SIG_IGN);
    try {
        runProgram();
    } catch (const std::exception& error) {
        SDL_Log("Vigil stopped: %s", error.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
