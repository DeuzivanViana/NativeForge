#include "audio/analysis.h"

#include <algorithm>
#include <cmath>

namespace kortavo::audio {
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

Loudness loudnessOf(media::AudioReader& reader, Micros from, Micros to, const Progress& progress) {
    constexpr size_t kWindow = media::kSampleRate / 10;
    constexpr double kSilence = 1e-5;        // power: 50 dB under the loudest there is
    constexpr double kFarBelow = 0.1;        // 10 dB under the average: pauses, breath
    Loudness loudness;
    std::vector<double> powers;
    std::vector<float> block(kWindow * 2);
    reader.seek(from);
    for (int64_t left = media::timeToSamples(to - from); left > 0 && !progress.cancelled();) {
        const size_t got = reader.read(block.data(), static_cast<size_t>(std::min<int64_t>(left, kWindow)));
        if (got == 0) break;
        left -= static_cast<int64_t>(got);
        double power = 0;
        for (size_t i = 0; i < got * 2; i++) {
            power += static_cast<double>(block[i]) * block[i];
            loudness.peak = std::max(loudness.peak, std::abs(block[i]));
        }
        powers.push_back(power / static_cast<double>(got * 2));
    }
    const auto averageOver = [&powers](double least) {
        double sum = 0;
        size_t count = 0;
        for (const double power : powers) {
            if (power < least) continue;
            sum += power;
            count++;
        }
        return count == 0 ? 0.0 : sum / static_cast<double>(count);
    };
    loudness.level = static_cast<float>(std::sqrt(averageOver(std::max(averageOver(kSilence) * kFarBelow, kSilence))));
    return loudness;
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

}  // namespace kortavo::audio
