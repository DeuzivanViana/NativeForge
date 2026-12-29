#include <cmath>
#include <numbers>
#include <numbers>

#include "audio/analysis.h"
#include "audio/mixer.h"
#include "check.h"
#include "samples.h"

using namespace kortavo;
using namespace kortavo::audio;

namespace {

float loudest(const std::vector<float>& samples, size_t from, size_t to) {
    float most = 0;
    for (size_t i = from; i < to; i++) most = std::max(most, std::fabs(samples[i]));
    return most;
}

// The pitch, from how often the left channel goes up through zero.
double pitchOf(const std::vector<float>& samples) {
    int rises = 0;
    for (size_t i = 2; i < samples.size(); i += 2) rises += samples[i - 2] <= 0 && samples[i] > 0;
    return rises / (static_cast<double>(samples.size()) / 2 / media::kSampleRate);
}

std::vector<float> stretched(double speed, bool keepPitch) {
    samples::ToneReader tone(60 * kSecond);
    TimeStretcher stretcher(speed, keepPitch);
    std::vector<float> all, block(1000 * 2);
    for (int i = 0; i < 96; i++) {
        stretcher.read([&](float* out, size_t frames) { return tone.read(out, frames); }, block.data(), 1000);
        all.insert(all.end(), block.begin(), block.end());
    }
    return all;
}

}  // namespace

TEST(a_faster_clip_keeps_its_pitch_when_asked_to) {
    for (const double speed : {0.5, 1.7, 3.0}) {
        CHECK(std::fabs(pitchOf(stretched(speed, true)) - 440) < 9);
        CHECK(std::fabs(pitchOf(stretched(speed, false)) - 440 * speed) < 5);
    }
}

TEST(stretched_sound_stays_as_loud) {
    const std::vector<float> sound = stretched(1.5, true);
    CHECK(loudest(sound, 0, sound.size()) < 0.52f);
    for (size_t at = 0; at + 4000 < sound.size(); at += 4000) CHECK(loudest(sound, at, at + 4000) > 0.42f);
}

TEST(the_mixer_plays_clips_at_their_time_and_volume) {
    timeline::Project project;
    const auto song = edit::addMedia(project, edit::addAsset(project, samples::music(4 * kSecond)), kSecond);
    project.clip(song)->sound.volume = 0.5f;
    samples::FakeLibrary library;
    Mixer mixer(library);
    std::vector<float> second(media::kSampleRate * 2);
    mixer.mix(project, 0, second.data(), media::kSampleRate);
    CHECK_EQ(0.0f, loudest(second, 0, second.size()));
    mixer.mix(project, kSecond, second.data(), media::kSampleRate);
    CHECK(std::fabs(loudest(second, 48000, 96000) - 0.25f) < 0.01f);
    mixer.mix(project, 5 * kSecond, second.data(), media::kSampleRate);
    CHECK_EQ(0.0f, loudest(second, 0, second.size()));
}

TEST(a_file_is_opened_once_while_it_plays_on) {
    timeline::Project project;
    edit::addMedia(project, edit::addAsset(project, samples::music()), 0);
    samples::FakeLibrary library;
    Mixer mixer(library);
    std::vector<float> block(1024 * 2);
    for (int i = 0; i < 100; i++) mixer.mix(project, media::samplesToTime(i * 1024), block.data(), 1024);
    CHECK_EQ(1, library.opened);
    mixer.mix(project, 30 * kSecond, block.data(), 1024);
    CHECK_EQ(2, library.opened);
}

TEST(loud_mixes_are_bent_and_not_cut) {
    timeline::Project project;
    const auto song = edit::addAsset(project, samples::music());
    for (int i = 0; i < 6; i++) edit::addMedia(project, song, 0);
    samples::FakeLibrary library;
    Mixer mixer(library);
    std::vector<float> second(media::kSampleRate * 2);
    mixer.mix(project, kSecond, second.data(), media::kSampleRate);
    const float most = loudest(second, 0, second.size());
    CHECK(most > 0.9f && most <= 1.0f);
}

TEST(fades_go_from_silence_to_silence) {
    timeline::Clip clip;
    clip.duration = 4 * kSecond;
    clip.sound.fadeIn = clip.sound.fadeOut = kSecond;
    CHECK_EQ(0.0f, gainAt(clip, 0));
    CHECK_EQ(0.5f, gainAt(clip, kSecond / 2));
    CHECK_EQ(1.0f, gainAt(clip, 2 * kSecond));
    CHECK_EQ(0.0f, gainAt(clip, 4 * kSecond));
}

TEST(a_waveform_has_the_peaks) {
    samples::ToneReader tone(3 * kSecond);
    const Waveform waveform = waveformOf(tone, Progress());
    CHECK_EQ(size_t{150}, waveform.peaks.size());
    CHECK(std::fabs(waveform.peak(kSecond, 2 * kSecond) - 0.5f) < 0.01f);
    CHECK_EQ(0.0f, waveform.peak(9 * kSecond, 10 * kSecond));
}

namespace {

// Half a second of silence, then a drum, and again.
class Drums final : public media::AudioReader {
public:
    void seek(Micros) override { at_ = 0; }
    size_t read(float* samples, size_t frames) override {
        size_t done = 0;
        for (; done < frames && at_ < media::kSampleRate * 8; done++, at_++) {
            const double t = static_cast<double>(at_ % (media::kSampleRate / 2)) / media::kSampleRate;
            samples[done * 2] = samples[done * 2 + 1] = static_cast<float>(0.8 * std::exp(-t * 25) * std::sin(2 * std::numbers::pi * 70 * t));
        }
        return done;
    }

private:
    int at_ = 0;
};

}  // namespace

TEST(finds_the_beats) {
    Drums drums;
    const std::vector<Micros> beats = beatsOf(drums, Progress());
    CHECK(beats.size() >= 14 && beats.size() <= 16);
    for (const Micros beat : beats) CHECK((beat + 30'000) % (kSecond / 2) < 60'000);
}

TEST(loudness_leaves_out_the_silence) {
    // A tone at half the loudness, and twice as long nothing.
    samples::ToneReader tone(2 * kSecond);
    const audio::Loudness loudness = audio::loudnessOf(tone, kSecond, 5 * kSecond, Progress());
    CHECK(std::abs(loudness.level - 0.5f / std::numbers::sqrt2_v<float>) < 0.01f);
    CHECK(std::abs(loudness.peak - 0.5f) < 0.01f);
}
