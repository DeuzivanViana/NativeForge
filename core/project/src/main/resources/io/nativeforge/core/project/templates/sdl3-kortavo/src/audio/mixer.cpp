#include "audio/mixer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace kortavo::audio {
namespace {

using timeline::Clip;

constexpr size_t kGainStep = 64;              // frames between two looks at the volume
constexpr Micros kNoSeek = kSecond / 500;     // rounding, not a jump
constexpr Micros kDeclick = kSecond / 200;    // cuts fade for 5 ms, or they would click
constexpr float kKnee = 0.8f;

// Leaves quiet sound alone and bends loud sound to stay below 1, instead of cutting it off.
float limited(float sample) {
    const float size = std::fabs(sample);
    if (size <= kKnee) return sample;
    const float bent = kKnee + (1 - kKnee) * std::tanh((size - kKnee) / (1 - kKnee));
    return sample < 0 ? -bent : bent;
}

float ramp(Micros time, Micros length) {
    return length <= 0 ? 1.0f : std::clamp(static_cast<float>(static_cast<double>(time) / static_cast<double>(length)), 0.0f, 1.0f);
}

}  // namespace

float gainAt(const Clip& clip, Micros local) {
    const float in = ramp(local, std::max(clip.sound.fadeIn, kDeclick)), out = ramp(clip.duration - local, std::max(clip.sound.fadeOut, kDeclick));
    return std::max(0.0f, clip.sound.volume.at(local)) * in * out;
}

void Mixer::mix(const timeline::Project& project, Micros time, float* samples, size_t frames) {
    std::fill(samples, samples + frames * 2, 0.0f);
    for (auto& [id, voice] : voices_) voice.used = false;
    const Micros end = time + media::samplesToTime(static_cast<int64_t>(frames));
    for (const timeline::Track& track : project.tracks) {
        if (track.muted) continue;
        for (const Clip& clip : track.clips) {
            if (clip.start < end && clip.end() > time && timeline::makesSound(project, clip)) add(project, clip, time, samples, frames);
        }
    }
    std::erase_if(voices_, [](const auto& entry) { return !entry.second.used; });
    std::transform(samples, samples + frames * 2, samples, limited);
}

Mixer::Voice& Mixer::voiceFor(const timeline::Project& project, const Clip& clip, Micros time) {
    const timeline::MediaContent& media = *clip.as<timeline::MediaContent>();
    const auto found = voices_.find(clip.id);
    if (found != voices_.end()) {
        Voice& voice = found->second;
        if (voice.media == media && voice.start == clip.start && std::llabs(voice.next - time) <= kNoSeek) return voice;
        voices_.erase(found);
    }
    Voice voice{library_.openAudio(project.asset(media.asset)->path), TimeStretcher(media.speed, media.keepPitch), media, clip.start, time};
    if (voice.reader) voice.reader->seek(timeline::sourceTimeAt(media, time - clip.start));
    return voices_.emplace(clip.id, std::move(voice)).first->second;
}

void Mixer::add(const timeline::Project& project, const Clip& clip, Micros time, float* samples, size_t frames) {
    // The clip may begin or end inside of this block.
    const auto skip = static_cast<size_t>(std::max<int64_t>(0, media::timeToSamples(clip.start - time)));
    const size_t end = std::min(frames, static_cast<size_t>(std::max<int64_t>(0, media::timeToSamples(clip.end() - time))));
    if (skip >= end) return;
    const size_t count = end - skip;
    const Micros from = std::max(time, clip.start);
    Voice& voice = voiceFor(project, clip, from);
    voice.used = true;
    voice.next = from + media::samplesToTime(static_cast<int64_t>(count));
    if (!voice.reader) return;

    scratch_.resize(count * 2);
    voice.stretcher.read([&voice](float* out, size_t wanted) { return voice.reader->read(out, wanted); }, scratch_.data(), count);
    float* out = samples + skip * 2;
    float gain = gainAt(clip, from - clip.start);
    for (size_t at = 0; at < count; at += kGainStep) {
        const size_t step = std::min(kGainStep, count - at);
        const float next = gainAt(clip, from - clip.start + media::samplesToTime(static_cast<int64_t>(at + step)));
        for (size_t i = 0; i < step; i++) {
            const float now = gain + (next - gain) * static_cast<float>(i) / static_cast<float>(step);
            out[(at + i) * 2] += scratch_[(at + i) * 2] * now;
            out[(at + i) * 2 + 1] += scratch_[(at + i) * 2 + 1] * now;
        }
        gain = next;
    }
}

void reverse(float* samples, size_t frames) {
    for (size_t i = 0, j = frames; i + 1 < j; i++) {
        j--;
        std::swap_ranges(samples + i * 2, samples + i * 2 + 2, samples + j * 2);
    }
}

}  // namespace kortavo::audio
