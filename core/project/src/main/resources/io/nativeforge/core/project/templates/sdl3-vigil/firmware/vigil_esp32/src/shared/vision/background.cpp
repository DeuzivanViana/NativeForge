#include "background.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace vigil::vision {
namespace {

constexpr float kFirstFlicker = 2.0f;
constexpr int kGainSteps = 32;  // steps of the histogram for a gain of 1
constexpr int kGainBins = 4 * kGainSteps;

}  // namespace

void Background::reset(const uint8_t* cells, int count) {
    mean_.resize(static_cast<size_t>(count));
    flicker_.assign(static_cast<size_t>(count), static_cast<uint16_t>(kFirstFlicker * (1 << kFraction)));
    for (int i = 0; i < count; i++) mean_[static_cast<size_t>(i)] = static_cast<uint16_t>(cells[i] << kFraction);
    gain_ = 1 << kGainFraction;
}

float Background::averageFlicker() const {
    if (flicker_.empty()) return 0;
    uint32_t sum = 0;
    for (const uint16_t value : flicker_) sum += value;
    return static_cast<float>(sum) / static_cast<float>(flicker_.size()) / (1 << kFraction);
}

void Background::estimateGain(const uint8_t* cells) {
    // The median ratio: people in the scene do not move it as they would an average.
    std::array<uint16_t, kGainBins> histogram{};
    const int count = size();
    for (int i = 0; i < count; i++) {
        const int usual = (mean_[static_cast<size_t>(i)] + kDark) >> kFraction;
        const int now = cells[i] + (kDark >> kFraction);
        histogram[static_cast<size_t>(std::min(now * kGainSteps / usual, kGainBins - 1))]++;
    }
    int bin = 0;
    for (int seen = histogram[0]; seen * 2 < count && bin < kGainBins - 1;) seen += histogram[static_cast<size_t>(++bin)];

    // A median among bins is coarse: the average of the ratios around it is not.
    int64_t now = 0, usual = 0;
    for (int i = 0; i < count; i++) {
        const int before = (mean_[static_cast<size_t>(i)] + kDark) >> kFraction, after = cells[i] + (kDark >> kFraction);
        if (std::abs(after * kGainSteps / before - bin) > 2) continue;
        now += after;
        usual += before;
    }
    gain_ = usual > 0 ? static_cast<int>((now << kGainFraction) / usual) : 1 << kGainFraction;
}

void Background::learn(const uint8_t* cells, const uint8_t* busy, float rate, float busyRate) {
    const int calmWeight = static_cast<int>(std::clamp(rate, 0.0f, 1.0f) * 1024);
    const int busyWeight = static_cast<int>(std::clamp(busyRate, 0.0f, 1.0f) * 1024);
    for (int i = 0; i < size(); i++) {
        const auto at = static_cast<size_t>(i);
        const int weight = busy[i] ? busyWeight : calmWeight;
        const int off = (cells[i] << kFraction) - mean_[at];
        // Rounded away from zero, or small differences would never be learned.
        mean_[at] = static_cast<uint16_t>(std::clamp(mean_[at] + (off * weight + (off > 0 ? 1023 : -1023)) / 1024, 0, 255 << kFraction));
        if (busy[i]) continue;
        const int change = std::abs(off) - flicker_[at];
        flicker_[at] = static_cast<uint16_t>(std::max(0, flicker_[at] + change * weight / 1024));
    }
}

}  // namespace vigil::vision
