// FreeCut: a video editor.
//
// This is the only file that knows every part of the program. It creates the concrete objects and hands them to the
// parts that need them, which only see interfaces. docs/ARCHITECTURE.md explains the rest.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <memory>

#include "base/files.h"
#include "captions/speech_finder.h"
#include "platform/egl_context.h"
#include "platform/platform_media.h"
#include "platform/sdl_audio.h"
#include "platform/sdl_phone.h"
#include "platform/sdl_window.h"
#include "ui/app.h"

using namespace freecut;

namespace {

std::string dataFolder() {
    const std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("NativeForge", "FreeCut"), SDL_free);
    return folder ? folder.get() : ".";
}

// What can turn speech into captions. A recognizer such as whisper.cpp goes here: see docs/CAPTIONS.md.
captions::Transcribers transcribers() { return {std::make_shared<captions::SpeechFinder>()}; }

void runProgram() {
    const platform::SdlLibrary sdl;
    platform::SdlWindow window("@PROJECT_NAME@");
    platform::Mailbox mailbox(platform::SdlWindow::wake);
    const std::unique_ptr<platform::SdlPhone> phone = platform::makePhone(window.handle(), mailbox);
    const std::unique_ptr<media::MediaLibrary> library = platform::makeMediaLibrary();
    const std::unique_ptr<media::MovieWriterFactory> writers = platform::makeMovieWriters();
    platform::EglGraphics graphics;
    platform::SdlSpeaker speaker;
    platform::SdlRecorder recorder(mailbox);
    const std::string folder = dataFolder();
    storage::ProjectStore store(files::join(folder, "projects"));
    storage::PreferencesFile preferences(files::join(folder, "preferences.json"));

    ui::App app({.library = *library,
                 .writers = *writers,
                 .graphics = graphics,
                 .output = speaker,
                 .recorder = recorder,
                 .store = store,
                 .phone = *phone,
                 .preferences = preferences,
                 .transcribers = transcribers(),
                 .wake = platform::SdlWindow::wake});
    window.run(app, *phone, mailbox);
}

}  // namespace

int main(int, char*[]) {
    try {
        runProgram();
    } catch (const std::exception& error) {
        SDL_Log("FreeCut stopped: %s", error.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
