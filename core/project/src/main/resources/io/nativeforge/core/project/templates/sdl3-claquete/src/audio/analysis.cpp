#include "audio/analysis.h"

#include <algorithm>
#include <cmath>

namespace claquete::audio {
namespace {

constexpr size_t kPeakWindow = media::kSampleRate / Waveform::kPerSecond;
constexpr size_t kBeatWindow = 512;       // 10.7 ms
constexpr size_t kAround = 40;            // windows on each side that a beat is compared with
constexpr float kOverAverage = 1.7f, kLeast = 0.02f;
constexpr float kLowPass = 0.02f;         // about 150 Hz

// Calls `each(samples, frames)` for the whole sound, in blocks of `frames`.
template <typename Each>
void forEachBlock(media::AudioReader& reader, size_t frames, const Progress& progress, Each each) {
    std::vector<float> block(frames * 2);
    reader.seek(0);
    while (!progress.cancelled()) {
        const size_t got = reader.read(block.data(), frames);
        if (got == 0) return;
        each(block.data(), got);
    }
}

}  // namespace

float Waveform::peak(Micros from, Micros to) const {
    const auto index = [this](Micros time) {
        return static_cast<size_t>(std::clamp<Micros>(time * kPerSecond / kSecond, 0, static_cast<Micros>(peaks.size())));
    };
    const size_t first = index(from), last = std::max(index(to), std::min(first + 1, peaks.size()));
    return first >= last ? 0.0f : *std::max_element(peaks.begin() + static_cast<std::ptrdiff_t>(first), peaks.begin() + static_cast<std::ptrdiff_t>(last));
}

Waveform waveformOf(media::AudioReader& reader, const Progress& progress) {
    Waveform waveform;
    forEachBlock(reader, kPeakWindow, progress, [&](const float* samples, size_t frames) {
        float peak = 0;
        for (size_t i = 0; i < frames * 2; i++) peak = std::max(peak, std::fabs(samples[i]));
        waveform.peaks.push_back(std::min(peak, 1.0f));
    });
    return waveform;
}

std::vector<Micros> beatsOf(media::AudioReader& reader, const Progress& progress, Micros closest) {
    std::vector<float> rises;  // how much louder than the window before
    float low = 0, before = 0;
    forEachBlock(reader, kBeatWindow, progress, [&](const float* samples, size_t frames) {
        float bass = 0, all = 0;
        for (size_t i = 0; i < frames; i++) {
            const float mono = (samples[i * 2] + samples[i * 2 + 1]) / 2;
            low += (mono - low) * kLowPass;
            bass += low * low;
            all += mono * mono;
        }
        const float loudness = std::sqrt(bass / static_cast<float>(frames)) * 2 + std::sqrt(all / static_cast<float>(frames));
        rises.push_back(std::max(0.0f, loudness - before));
        before = loudness;
    });

    std::vector<Micros> beats;
    for (size_t i = 0; i < rises.size(); i++) {
        const size_t from = i > kAround ? i - kAround : 0, to = std::min(i + kAround + 1, rises.size());
        float sum = 0, most = 0;
        for (size_t n = from; n < to; n++) sum += rises[n];
        for (size_t n = i > 3 ? i - 3 : 0; n < std::min(i + 4, rises.size()); n++) most = std::max(most, rises[n]);
        const float average = sum / static_cast<float>(to - from);
        if (rises[i] < most || rises[i] < kLeast || rises[i] < average * kOverAverage) continue;
        const Micros time = media::samplesToTime(static_cast<int64_t>(i * kBeatWindow));
        if (beats.empty() || time - beats.back() >= closest) beats.push_back(time);
    }
    return beats;
}

}  // namespace claquete::audio
