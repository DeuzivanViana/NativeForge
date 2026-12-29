#include "engine/transcription.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "audio/mixer.h"

namespace kortavo::engine {
namespace {

constexpr int kStep = media::kSampleRate / captions::Speech::kRate;
static_assert(kStep * captions::Speech::kRate == media::kSampleRate);
constexpr size_t kTaps = 48;
constexpr size_t kBlock = 4800;

// Takes away what a third of the samples cannot hold, over 7 kHz, which would come back as noise.
std::array<float, kTaps> lowPass() {
    std::array<float, kTaps> taps{};
    constexpr double kCut = 7000.0 / media::kSampleRate, kMiddle = (kTaps - 1) / 2.0;
    double sum = 0;
    for (size_t i = 0; i < kTaps; i++) {
        const double x = static_cast<double>(i) - kMiddle, turn = 2 * std::numbers::pi;
        const double window = 0.54 - 0.46 * std::cos(turn * static_cast<double>(i) / (kTaps - 1));
        taps[i] = static_cast<float>(std::sin(turn * kCut * x) / (std::numbers::pi * x) * window);
        sum += taps[i];
    }
    for (float& tap : taps) tap = static_cast<float>(tap / sum);
    return taps;
}

}  // namespace

Status listen(const timeline::Project& project, bool musicToo, media::MediaLibrary& library, Progress& progress, captions::Speech& speech) {
    timeline::Project heard = project;
    if (!musicToo) std::erase_if(heard.tracks, [](const timeline::Track& track) { return track.kind == timeline::TrackKind::Audio; });
    const std::array<float, kTaps> taps = lowPass();
    const int64_t total = media::timeToSamples(heard.duration());
    audio::Mixer mixer(library);
    std::vector<float> stereo(kBlock * 2), mono(kTaps);  // begins with silence for the filter to look back on
    speech.samples.clear();
    speech.samples.reserve(static_cast<size_t>(total / kStep));
    for (int64_t at = 0; at < total; at += kBlock) {
        if (progress.cancelled()) return Status::cancelled();
        mixer.mix(heard, media::samplesToTime(at), stereo.data(), kBlock);
        for (size_t i = 0; i < kBlock; i++) mono.push_back((stereo[i * 2] + stereo[i * 2 + 1]) / 2);
        for (size_t i = 0; i < kBlock; i += kStep) {
            float sum = 0;
            for (size_t tap = 0; tap < kTaps; tap++) sum += mono[i + tap] * taps[tap];
            speech.samples.push_back(sum);
        }
        mono.erase(mono.begin(), mono.begin() + static_cast<std::ptrdiff_t>(kBlock));
        progress.report(static_cast<double>(at) / static_cast<double>(total));
    }
    return Status::success();
}

Status transcribe(const timeline::Project& project, bool musicToo, captions::Transcriber& transcriber, const captions::Request& request, media::MediaLibrary& library,
                  Progress& progress, std::vector<captions::Transcript>& found) {
    captions::Speech speech;
    if (Status status = listen(project, musicToo, library, progress, speech); !status.ok()) return status;
    progress.report(0);
    if (Status status = transcriber.transcribe(speech, request, progress, found); !status.ok()) return status;
    std::erase_if(found, [](const captions::Transcript& transcript) { return transcript.cues.empty(); });
    if (found.empty()) return Status::failure("No speech was found in this project");
    if (transcriber.writesText()) {
        for (captions::Transcript& transcript : found) transcript.cues = captions::reflow(transcript.cues, captions::limitsFor(transcript.language));
    }
    return Status::success();
}

}  // namespace kortavo::engine
