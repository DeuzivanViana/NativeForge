#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "base/status.h"
#include "base/time.h"

namespace kortavo::media {

enum class VideoCodec { H264, Hevc };

struct MovieFormat {
    int width = 1080, height = 1920;  // even
    int framesPerSecond = 30;
    int videoBitRate = 10'000'000, audioBitRate = 192'000;
    VideoCodec codec = VideoCodec::H264;
    bool everyFrameWhole = false;  // none needs the ones before it: large, and quick to read in any order
};

// Writes a movie file. Pictures are drawn with OpenGL ES into the frame that is current between beginFrame() and
// endFrame(); on phones that is the encoder's own memory, so they are never copied. Used by one thread.
class MovieWriter {
public:
    virtual ~MovieWriter() = default;

    // The framebuffer to draw the next picture in.
    virtual unsigned beginFrame() = 0;
    virtual Status endFrame(Micros time) = 0;
    // Pairs of samples that follow those of the last call.
    virtual Status addSound(const float* samples, size_t frames) = 0;
    // Completes the file; without it, what was written is of no use.
    virtual Status finish() = 0;
};

class MovieWriterFactory {
public:
    virtual ~MovieWriterFactory() = default;
    // On the thread that will use it. Null, and why in `status`, when the device cannot encode the format.
    virtual std::unique_ptr<MovieWriter> create(const std::string& path, const MovieFormat& format, Status& status) = 0;
    // Who does the work, for the user. Empty when it is not known, or not yet.
    virtual std::string encoderName(VideoCodec codec) = 0;
};

}  // namespace kortavo::media
