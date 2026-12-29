#pragma once

#include <map>
#include <memory>

#include "audio/time_stretcher.h"
#include "media/media_library.h"
#include "timeline/project.h"

namespace kortavo::audio {

// Turns a project into sound: every clip that is heard, at its speed, with its volume and fades. The preview and the
// export use the same mixer, so what was heard is what is exported.
class Mixer {
public:
    explicit Mixer(media::MediaLibrary& library) : library_(library) {}

    // Writes `frames` pairs of samples from `time` on. Calls that follow each other make one sound without seams.
    void mix(const timeline::Project& project, Micros time, float* samples, size_t frames);

private:
    // A clip being played: its file, open at the right place.
    struct Voice {
        std::unique_ptr<media::AudioReader> reader;  // null: the file cannot be read
        TimeStretcher stretcher;
        timeline::MediaContent media;
        Micros start;      // of the clip
        Micros next;       // the time that continues without a seek
        bool used = true;
    };

    Voice& voiceFor(const timeline::Project& project, const timeline::Clip& clip, Micros time);
    void add(const timeline::Project& project, const timeline::Clip& clip, Micros time, float* samples, size_t frames);

    media::MediaLibrary& library_;
    std::map<timeline::ClipId, Voice> voices_;
    std::vector<float> scratch_;
};

// Turns pairs of samples around, the last one first.
void reverse(float* samples, size_t frames);

// The volume of a clip at a time from its start, fades included.
float gainAt(const timeline::Clip& clip, Micros local);

}  // namespace kortavo::audio
