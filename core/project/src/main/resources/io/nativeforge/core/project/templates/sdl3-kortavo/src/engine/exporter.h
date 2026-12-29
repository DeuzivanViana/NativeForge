#pragma once

#include <string>

#include "base/progress.h"
#include "engine/devices.h"
#include "media/media_library.h"
#include "media/movie_writer.h"
#include "timeline/project.h"

namespace kortavo::engine {

struct ExportSettings {
    int shortSide = 1080;
    int framesPerSecond = 30;
    float quality = 0.5f;  // 0 to 1
    media::VideoCodec codec = media::VideoCodec::H264;
};

media::MovieFormat formatFor(const timeline::Project& project, const ExportSettings& settings);
// A guess in bytes, for the screen.
int64_t expectedSize(const media::MovieFormat& format, Micros duration);

struct ExportTools {
    media::MediaLibrary& library;
    media::MovieWriterFactory& writers;
    Graphics& graphics;
};

enum class Direction { Forwards, Backwards };

// Writes the whole project to `path`, on the thread that calls it. What is unfinished is deleted.
Status exportMovie(const timeline::Project& project, const media::MovieFormat& format, const std::string& path, const ExportTools& tools, Progress& progress,
                   Direction direction = Direction::Forwards);

// One moment of the project as a picture `height` pixels high, on the thread that calls it. Empty when it cannot be made.
Pixels paintStill(const timeline::Project& project, Micros time, int height, media::MediaLibrary& library, Graphics& graphics);

}  // namespace kortavo::engine
