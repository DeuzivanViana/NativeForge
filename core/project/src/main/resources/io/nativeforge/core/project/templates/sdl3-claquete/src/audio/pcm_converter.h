#pragma once

#include <cstddef>
#include <vector>

namespace claquete::audio {

// Turns the sound of a decoder, of any rate and number of channels, into pairs at media::kSampleRate.
class PcmConverter {
public:
    PcmConverter(int rate, int channels);

    // Appends the converted sound to `out`. Blocks that follow each other join without a click.
    void convert(const float* samples, size_t frames, std::vector<float>& out);

private:
    int channels_;
    double step_;          // input frames for each output frame
    double position_ = 0;  // of the next output frame, from last_
    float last_[2] = {0, 0};
};

}  // namespace claquete::audio
