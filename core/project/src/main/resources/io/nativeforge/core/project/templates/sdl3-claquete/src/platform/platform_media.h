#pragma once

#include <memory>

#include "media/media_library.h"
#include "media/movie_writer.h"

namespace claquete::platform {

// The codecs of the device: MediaCodec on Android (android_media.cpp, android_movie_writer.cpp), and the programs
// ffmpeg and ffprobe on a computer (desktop_media.cpp).
std::unique_ptr<media::MediaLibrary> makeMediaLibrary();
std::unique_ptr<media::MovieWriterFactory> makeMovieWriters();

}  // namespace claquete::platform
