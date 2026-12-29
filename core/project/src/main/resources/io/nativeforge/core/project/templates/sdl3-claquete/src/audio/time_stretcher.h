#pragma once

#include <cstddef>
#include <functional>
#include <vector>

namespace claquete::audio {

// Plays sound faster or slower. With `keepPitch` voices stay themselves (WSOLA: short pieces laid over each other where
// they fit best); without, it is a tape at another speed. All sound is in pairs, left and right.
class TimeStretcher {
public:
    // Reads the sound at its normal speed: fills `samples` with up to `frames` pairs and returns how many.
    using Source = std::function<size_t(float* samples, size_t frames)>;

    TimeStretcher(double speed, bool keepPitch) : speed_(speed), keepPitch_(keepPitch) {}

    // Silence once the source has ended.
    void read(const Source& source, float* samples, size_t frames);

private:
    void fill(const Source& source, size_t frames);
    void drop(size_t frames);
    void readTape(const Source& source, float* samples, size_t frames);
    void readPieces(const Source& source, float* samples, size_t frames);
    void addPiece(const Source& source);
    size_t bestOffset(size_t near) const;

    double speed_;
    bool keepPitch_;
    std::vector<float> input_;   // read but not used up yet
    std::vector<float> output_;  // made but not taken yet
    std::vector<float> tail_;    // the end of the last piece, which fades into the next
    double position_ = 0;        // in input_, of the next piece or sample
};

}  // namespace claquete::audio
