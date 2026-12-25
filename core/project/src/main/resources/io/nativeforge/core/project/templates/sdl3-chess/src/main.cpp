// Nightfile: chess against the CPU.
//
// This is the only file that knows every part of the program. It creates the concrete objects and hands them
// to the parts that need them, which only see interfaces. docs/ARCHITECTURE.md explains the rest.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <random>

#include "engine/difficulty.h"
#include "engine/engine_advisor.h"
#include "game/paced_advisor.h"
#include "platform/file_game_store.h"
#include "platform/sdl_window.h"
#include "platform/synth_sound_player.h"
#include "ui/app.h"

using namespace nightfile;

namespace {

constexpr std::chrono::milliseconds kShortestThought{600};

std::filesystem::path savedGameFile() {
    const std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("NativeForge", "Nightfile"), SDL_free);
    return std::filesystem::path(folder ? folder.get() : "") / "nightfile-game.txt";
}

void runProgram() {
    const platform::SdlLibrary sdl;
    platform::SdlWindow window("@PROJECT_NAME@");
    platform::SynthSoundPlayer sound;
    platform::FileGameStore store(savedGameFile());

    std::random_device entropy;
    engine::EngineAdvisor engine(entropy());
    game::PacedAdvisor opponent(engine, kShortestThought, std::chrono::steady_clock::now);
    engine::EngineAdvisor hintAdvisor(entropy());

    ui::App app({.opponent = opponent,
                 .hintAdvisor = hintAdvisor,
                 .store = store,
                 .sound = sound,
                 .levels = engine::levels(),
                 .tossCoin = [&entropy] { return entropy() % 2 == 0; }});
    window.run(app);
}

}  // namespace

int main(int, char*[]) {
    try {
        runProgram();
    } catch (const std::exception& error) {
        SDL_Log("Nightfile stopped: %s", error.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
