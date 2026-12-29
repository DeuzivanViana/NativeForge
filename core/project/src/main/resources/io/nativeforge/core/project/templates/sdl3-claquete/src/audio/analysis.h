#pragma once

#include <vector>

#include "base/progress.h"
#include "media/media_library.h"

namespace claquete::audio {

// The loudest sample of each fiftieth of a second, from 0 to 1: enough to draw a waveform of any length.
struct Waveform {
    static constexpr int kPerSecond = 50;

    std::vector<float> peaks;

    // The loudest between two times.
    float peak(Micros from, Micros to) const;
};

Waveform waveformOf(media::AudioReader& reader, const Progress& progress);

// Where the beats of music are: moments that suddenly get louder in the bass and drums, no closer than `closest`.
std::vector<Micros> beatsOf(media::AudioReader& reader, const Progress& progress, Micros closest = kSecond / 4);

}  // namespace claquete::audio
