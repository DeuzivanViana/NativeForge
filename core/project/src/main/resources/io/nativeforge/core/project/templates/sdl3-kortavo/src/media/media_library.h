// What the program needs from the codecs of the device. platform/ has one implementation for Android and one for
// computers; the tests have their own.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>

#include "base/status.h"
#include "media/frame.h"
#include "timeline/project.h"

namespace kortavo::media {

// Sound is always two channels of this rate, as numbers from -1 to 1, left and right by turns.
constexpr int kSampleRate = 48'000;
constexpr int kChannels = 2;

constexpr Micros samplesToTime(int64_t samples) { return samples * kSecond / kSampleRate; }
constexpr int64_t timeToSamples(Micros time) { return time * kSampleRate / kSecond; }

class VideoReader {
public:
    virtual ~VideoReader() = default;
    // The frame shown at `time`, waiting for the decoder. Fast when times go forward. Null when it was stopped, or when the
    // decoder has failed: then this reader is of no more use, and the file must be opened again.
    virtual FramePtr frameAt(Micros time) = 0;
    // The same for who would rather see something: after about `patience` the frame that was reached by then, with `there`
    // false. The next call goes on from it, so a decoder slower than the movie still shows it moving.
    virtual FramePtr frameBy(Micros time, std::chrono::milliseconds patience, bool& there) {
        (void)patience;
        there = true;
        return frameAt(time);
    }
    // Some frame not long before `time` that comes soon, for a finger that moves on or a small picture. A call of
    // frameAt() for the same time goes on from there.
    virtual FramePtr frameNear(Micros time) { return frameAt(time); }
    // While `stop` is true, which another thread may make it, a call may end early and without a frame.
    virtual void stopWhen(const std::atomic<bool>* stop) { (void)stop; }
};

class AudioReader {
public:
    virtual ~AudioReader() = default;
    virtual void seek(Micros time) = 0;
    // How many of `frames` pairs of samples were read; fewer at the end only.
    virtual size_t read(float* samples, size_t frames) = 0;
};

// Every method may be called from any thread; each reader then belongs to the thread that uses it.
class MediaLibrary {
public:
    virtual ~MediaLibrary() = default;

    // What a file is. Fills everything of `asset` but its id and name.
    virtual Status probe(const std::string& path, timeline::Asset& asset) = 0;
    // Null when the file cannot be decoded.
    virtual std::unique_ptr<VideoReader> openVideo(const std::string& path) = 0;
    virtual std::unique_ptr<AudioReader> openAudio(const std::string& path) = 0;
    virtual FramePtr loadImage(const std::string& path) = 0;
};

}  // namespace kortavo::media
