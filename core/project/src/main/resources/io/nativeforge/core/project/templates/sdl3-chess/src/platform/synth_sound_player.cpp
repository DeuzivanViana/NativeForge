#include "platform/synth_sound_player.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>

namespace nightfile::platform {
namespace {

constexpr int kSampleRate = 44'100;

/// Mixes tones and knocks into one buffer.
class Mixer {
public:
    explicit Mixer(float seconds) : samples_(static_cast<std::size_t>(seconds * kSampleRate)) {}

    /// A sine that fades by e every [decay] seconds.
    Mixer& tone(float start, float frequency, float decay, float volume) {
        return add(start, [=](float time) {
            constexpr float kAttack = 0.002F;  // starting at full volume would click
            const float attack = std::min(time / kAttack, 1.0F);
            return volume * attack * std::exp(-time / decay) * std::sin(2 * std::numbers::pi_v<float> * frequency * time);
        });
    }

    /// A piece put down on a wooden board: three dull resonances and a tick of noise.
    Mixer& knock(float start, float pitch, float volume) {
        tone(start, 215 * pitch, 0.030F, volume * 0.7F);
        tone(start, 540 * pitch, 0.018F, volume * 0.5F);
        tone(start, 1240 * pitch, 0.008F, volume * 0.3F);
        return add(start, [this, volume](float time) { return volume * 0.35F * std::exp(-time / 0.004F) * noise(); });
    }

    std::vector<float> take() { return std::move(samples_); }

private:
    template <typename Wave>
    Mixer& add(float start, Wave&& wave) {
        const auto first = static_cast<std::size_t>(start * kSampleRate);
        for (std::size_t index = first; index < samples_.size(); ++index) {
            samples_[index] += wave(static_cast<float>(index - first) / kSampleRate);
        }
        return *this;
    }

    float noise() {
        noiseState_ = noiseState_ * 1'664'525U + 1'013'904'223U;
        return static_cast<float>(noiseState_ >> 16) / 32'768.0F - 1.0F;
    }

    std::vector<float> samples_;
    std::uint32_t noiseState_ = 1;
};

}  // namespace

SynthSoundPlayer::SynthSoundPlayer() {
    const SDL_AudioSpec format{SDL_AUDIO_F32, 1, kSampleRate};
    stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr));
    if (!stream_) {
        SDL_Log("No sound: %s", SDL_GetError());
        return;
    }
    for (const auto sound : {ui::Sound::Move, ui::Sound::Capture, ui::Sound::Castle, ui::Sound::Check, ui::Sound::GameEnd}) {
        sounds_[sound] = synthesize(sound);
    }
    SDL_ResumeAudioStreamDevice(stream_.get());
}

void SynthSoundPlayer::play(ui::Sound sound) {
    if (!stream_ || isMuted_) return;
    const Samples& samples = sounds_.at(sound);
    SDL_ClearAudioStream(stream_.get());  // the newest event is the one to hear
    SDL_PutAudioStreamData(stream_.get(), samples.data(), static_cast<int>(samples.size() * sizeof(float)));
}

SynthSoundPlayer::Samples SynthSoundPlayer::synthesize(ui::Sound sound) {
    switch (sound) {
        case ui::Sound::Move: return Mixer(0.2F).knock(0, 1, 0.8F).take();
        case ui::Sound::Capture: return Mixer(0.25F).knock(0, 1.35F, 0.8F).knock(0.035F, 0.8F, 0.9F).take();
        case ui::Sound::Castle: return Mixer(0.35F).knock(0, 1.1F, 0.8F).knock(0.12F, 0.9F, 0.8F).take();
        case ui::Sound::Check: return Mixer(0.5F).knock(0, 1, 0.7F).tone(0.02F, 880, 0.09F, 0.22F).tone(0.02F, 1320, 0.06F, 0.12F).take();
        case ui::Sound::GameEnd:
            return Mixer(1.4F).tone(0, 392, 0.3F, 0.2F).tone(0.13F, 523.25F, 0.3F, 0.2F).tone(0.26F, 659.25F, 0.4F, 0.2F).take();
    }
    return {};
}

}  // namespace nightfile::platform
