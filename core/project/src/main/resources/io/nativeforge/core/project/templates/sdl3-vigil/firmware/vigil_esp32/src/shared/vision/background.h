// What the scene looks like when nothing happens: for each cell its usual brightness and how much it flickers. Leaves in
// the wind and a noisy sensor flicker, so they need a larger change to be noticed.
#pragma once

#include <cstdint>
#include <vector>

namespace vigil::vision {

class Background {
public:
    void reset(const uint8_t* cells, int count);
    int size() const { return static_cast<int>(mean_.size()); }

    int usual(int cell) const { return mean_[static_cast<size_t>(cell)] >> kFraction; }
    // The usual brightness of a cell under today's light, see setGain().
    int expected(int cell) const {
        const int value = (((mean_[static_cast<size_t>(cell)] + kDark) >> kFraction) * gain_ >> kGainFraction) - (kDark >> kFraction);
        return value < 0 ? 0 : value > 255 ? 255 : value;
    }
    // Mean difference to the usual brightness, in gray levels.
    float flicker(int cell) const { return static_cast<float>(flicker_[static_cast<size_t>(cell)]) / (1 << kFraction); }
    float averageFlicker() const;

    // Follows the camera's automatic exposure: how much brighter than usual the whole frame is.
    void estimateGain(const uint8_t* cells);
    float gain() const { return static_cast<float>(gain_) / (1 << kGainFraction); }

    // Learns the cells: those with a mark in `busy` with weight `busyRate` and the rest with `rate` (0 to 1).
    void learn(const uint8_t* cells, const uint8_t* busy, float rate, float busyRate);

private:
    static constexpr int kFraction = 7;       // bits after the point of mean_ and flicker_
    static constexpr int kGainFraction = 8;
    static constexpr int kDark = 8 << kFraction;  // keeps ratios of dark cells calm

    std::vector<uint16_t> mean_, flicker_;
    int gain_ = 1 << kGainFraction;
};

}  // namespace vigil::vision
