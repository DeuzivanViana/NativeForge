// Inode: an expert file manager.
//
// This is the only file that knows every part of the program. It creates the concrete objects and hands them to the
// parts that need them, which only see interfaces. docs/ARCHITECTURE.md explains the rest.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <memory>

#include "actions/catalog.h"
#include "files/path.h"
#include "platform/phone.h"
#include "platform/sdl_pictures.h"
#include "platform/sdl_window.h"
#include "platform/settings_file.h"
#include "ui/app.h"
#include "viewers/viewers.h"

using namespace inode;

namespace {

std::string settingsPath() {
    const std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("NativeForge", "Inode"), SDL_free);
    return files::join(folder ? folder.get() : ".", "inode-settings.txt");
}

// What the program offers: add a feature to actions/ or viewers/, not here.
ui::Features allFeatures() {
    ui::Features features = actions::builtInFeatures();
    for (ui::FileHandler& viewer : viewers::builtInViewers()) features.handlers.push_back(std::move(viewer));
    return features;
}

void runProgram() {
    const platform::SdlLibrary sdl;
    platform::SdlWindow window("@PROJECT_NAME@");
    platform::SdlPictures pictures(window.renderer());
    platform::SettingsFile settings(settingsPath());
    const std::unique_ptr<platform::Phone> phone = platform::makePhone();

    ui::App app({.services = phone->services(),
                 .settings = settings,
                 .pictures = pictures,
                 .features = allFeatures(),
                 .wake = platform::SdlWindow::wake});
    window.run(app, *phone);
}

}  // namespace

int main(int, char*[]) {
    try {
        runProgram();
    } catch (const std::exception& error) {
        SDL_Log("Inode stopped: %s", error.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
