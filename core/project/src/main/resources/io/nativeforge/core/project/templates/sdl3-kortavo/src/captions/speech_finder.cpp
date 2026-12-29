#include "captions/speech_finder.h"

#include <algorithm>
#include <cmath>

namespace kortavo::captions {
namespace {

constexpr size_t kWindow = Speech::kRate / 50;  // 20 ms
constexpr Micros kWindowTime = kSecond / 50;
constexpr int kHangover = 18;       // windows a pause may last inside a phrase
constexpr int kShortest = 10;       // windows below which it was a click
constexpr int kLongestPhrase = 200;
constexpr float kOverNoise = 3.2f;  // times the background's loudness
constexpr float kFaintest = 0.006f;

// Loudness of each window without what lies below a voice, such as wind and hum.
std::vector<float> loudness(const std::vector<float>& samples) {
    std::vector<float> windows;
    windows.reserve(samples.size() / kWindow + 1);
    float before = 0, high = 0;
    for (size_t at = 0; at + kWindow <= samples.size(); at += kWindow) {
        float sum = 0;
        for (size_t i = at; i < at + kWindow; i++) {
            high = 0.94f * (high + samples[i] - before);
            before = samples[i];
            sum += high * high;
        }
        windows.push_back(std::sqrt(sum / static_cast<float>(kWindow)));
    }
    return windows;
}

float backgroundOf(std::vector<float> windows) {
    const auto quiet = windows.begin() + static_cast<std::ptrdiff_t>(windows.size() / 5);
    std::nth_element(windows.begin(), quiet, windows.end());
    return *quiet;
}

}  // namespace

Status SpeechFinder::transcribe(const Speech& speech, const Request&, Progress& progress, std::vector<Transcript>& found) {
    std::vector<Cue>& cues = found.emplace_back().cues;
    const std::vector<float> windows = loudness(speech.samples);
    if (windows.empty()) return Status::success();
    const float threshold = std::max(kFaintest, backgroundOf(windows) * kOverNoise);

    int start = -1, last = -1;  // of the phrase that goes on
    const auto close = [&] {
        if (start >= 0 && last - start + 1 >= kShortest) cues.push_back({start * kWindowTime, (last + 1) * kWindowTime, kToBeWritten, {}});
        start = -1;
    };
    const auto count = static_cast<int>(windows.size());
    for (int i = 0; i < count; i++) {
        if (progress.cancelled()) return Status::cancelled();
        if (windows[static_cast<size_t>(i)] > threshold) {
            if (start < 0) start = i;
            last = i;
        }
        if (start >= 0 && (i - last > kHangover || i - start >= kLongestPhrase)) close();
        progress.report(static_cast<double>(i) / count);
    }
    close();
    return Status::success();
}

}  // namespace kortavo::captions
