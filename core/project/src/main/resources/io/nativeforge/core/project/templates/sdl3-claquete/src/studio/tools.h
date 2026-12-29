#pragma once

#include <functional>

#include "captions/transcriber.h"
#include "engine/devices.h"
#include "media/media_library.h"
#include "media/movie_writer.h"
#include "storage/project_store.h"
#include "studio/phone.h"

namespace claquete::studio {

// Everything outside of the project that editing needs, put together in main.cpp.
struct Tools {
    media::MediaLibrary& library;
    media::MovieWriterFactory& writers;
    engine::Graphics& graphics;
    engine::AudioOutput& output;
    engine::SoundRecorder& recorder;
    storage::ProjectStore& store;
    Phone& phone;
    captions::Transcribers transcribers;
    std::function<void()> wake;  // makes the screen look again; from any thread
};

}  // namespace claquete::studio
