#include "audio/pcm_converter.h"

#include <algorithm>

#include "media/media_library.h"

namespace claquete::audio {
namespace {

constexpr float kCenterShare = 0.7071f, kWithCenter = 1 / (1 + kCenterShare);

}  // namespace

PcmConverter::PcmConverter(int rate, int channels) : channels_(std::max(channels, 1)), step_(static_cast<double>(std::max(rate, 1)) / media::kSampleRate) {}

void PcmConverter::convert(const float* samples, size_t frames, std::vector<float>& out) {
    if (frames == 0) return;
    const auto channels = static_cast<size_t>(channels_);
    // Frame 0 is the last of the block before.
    const auto sample = [&](size_t frame, size_t side) {
        if (frame == 0) return last_[side];
        const float* in = samples + (frame - 1) * channels;
        if (channels_ == 1) return in[0];
        // From three on the third is in the middle, where voices are.
        return channels_ == 2 ? in[side] : (in[side] + in[2] * kCenterShare) * kWithCenter;
    };
    const auto end = static_cast<double>(frames);
    out.reserve(out.size() + static_cast<size_t>(end / step_ + 2) * 2);
    for (; position_ < end; position_ += step_) {
        const auto at = static_cast<size_t>(position_);
        const auto part = static_cast<float>(position_ - static_cast<double>(at));
        for (size_t side = 0; side < 2; side++) out.push_back(sample(at, side) * (1 - part) + sample(at + 1, side) * part);
    }
    position_ -= end;
    const float left = sample(frames, 0), right = sample(frames, 1);
    last_[0] = left;
    last_[1] = right;
}

}  // namespace claquete::audio
