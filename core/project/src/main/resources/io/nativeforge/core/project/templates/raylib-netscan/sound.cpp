// Sound effects synthesized on the fly: no sound files.
//
// raylib pulls audio from a callback on its own thread (SetAudioStreamCallback). Each effect
// starts a few voices: a waveform whose pitch slides between two frequencies, with a quick attack
// and an exponential decay, optionally delayed so several voices make an arpeggio. A "drone"
// voice follows the live speed while a speed test runs. Everything is mixed, soft-clipped and
// bit-crushed a little for an 8-bit terminal feel.
#include "ui.h"

#include <cmath>
#include <mutex>

namespace {

enum Wave { Square, Triangle, Saw, Noise, Sine };

struct Voice {
    bool active = false;
    Wave wave = Square;
    float from = 440, to = 440, duty = 0.5f, volume = 0.2f;
    int delay = 0, length = 1, played = 0;
    float phase = 0;
    uint32_t noise = 1;
    float held = 0;
};

constexpr int kRate = 44100;
constexpr int kVoices = 24;

std::mutex mixLock;
Voice voices[kVoices];
bool muted = false;
float droneTarget = 0, droneFrequency = 0, dronePhase = 0, droneLevel = 0;
AudioStream stream;
bool ready = false;
uint32_t seed = 0x2545F491u;

float randomUnit() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed & 0xFFFFFF) / 16777216.0f;
}

float sample(Voice& v) {
    const float t = static_cast<float>(v.played) / static_cast<float>(v.length);
    const float frequency = v.from * std::pow(v.to / v.from, t);
    v.phase += frequency / kRate;
    v.phase -= std::floor(v.phase);
    float s;
    switch (v.wave) {
        case Square: s = v.phase < v.duty ? 1.0f : -1.0f; break;
        case Triangle: s = 4.0f * std::fabs(v.phase - 0.5f) - 1.0f; break;
        case Saw: s = 2.0f * v.phase - 1.0f; break;
        case Sine: s = std::sin(v.phase * 6.2831853f); break;
        default:  // noise held for one period: high frequency = hiss, low = crunch
            if (v.phase < frequency / kRate) {
                v.noise = v.noise * 1103515245u + 12345u;
                v.held = static_cast<float>((v.noise >> 16) & 0x7FFF) / 16384.0f - 1.0f;
            }
            s = v.held;
    }
    const int attack = kRate / 500;
    const float envelope = v.played < attack ? static_cast<float>(v.played) / attack : std::exp(-5.0f * t);
    return s * envelope * v.volume;
}

void fill(void* buffer, unsigned int frames) {
    auto* out = static_cast<float*>(buffer);
    std::lock_guard<std::mutex> guard(mixLock);
    for (unsigned int i = 0; i < frames; i++) {
        float mix = 0;
        for (Voice& v : voices) {
            if (!v.active) continue;
            if (v.delay > 0) {
                v.delay--;
                continue;
            }
            mix += sample(v);
            if (++v.played >= v.length) v.active = false;
        }
        // The speed-test drone: two detuned squares gliding towards the target pitch.
        droneLevel += ((droneTarget > 0 ? 0.05f : 0.0f) - droneLevel) * 0.0005f;
        if (droneLevel > 0.0005f) {
            if (droneTarget > 0) droneFrequency += (droneTarget - droneFrequency) * 0.0004f;
            dronePhase += droneFrequency / kRate;
            dronePhase -= std::floor(dronePhase);
            const float second = std::fmod(dronePhase * 1.007f, 1.0f);
            mix += ((dronePhase < 0.5f ? 1.0f : -1.0f) + (second < 0.3f ? 0.6f : -0.6f)) * droneLevel;
        }
        if (muted) mix = 0;
        mix = std::tanh(mix * 1.4f);              // soft clip
        mix = std::round(mix * 48.0f) / 48.0f;     // light bit crush
        out[i] = mix;
    }
}

void voice(Wave wave, float from, float to, float seconds, float volume, float delaySeconds = 0, float duty = 0.5f) {
    std::lock_guard<std::mutex> guard(mixLock);
    for (Voice& v : voices) {
        if (v.active) continue;
        v = Voice{};
        v.active = true;
        v.wave = wave;
        v.from = from;
        v.to = to;
        v.duty = duty;
        v.volume = volume;
        v.length = std::max(1, static_cast<int>(seconds * kRate));
        v.delay = static_cast<int>(delaySeconds * kRate);
        v.noise = seed;
        return;
    }
}

}  // namespace

void soundInit() {
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    SetAudioStreamBufferSizeDefault(1024);
    stream = LoadAudioStream(kRate, 32, 1);
    SetAudioStreamCallback(stream, fill);
    PlayAudioStream(stream);
    ready = true;
}

void soundQuit() {
    if (!ready) return;
    UnloadAudioStream(stream);
    CloseAudioDevice();
    ready = false;
}

void soundMute(bool mute) {
    std::lock_guard<std::mutex> guard(mixLock);
    muted = mute;
}

void soundDrone(float mbps) {
    std::lock_guard<std::mutex> guard(mixLock);
    // 0 Mbps = silent; 1 Mbps = 110 Hz ... 1 Gbps = ~880 Hz, on a log scale like the gauge.
    droneTarget = mbps <= 0 ? 0 : 110.0f * std::pow(2.0f, std::min(3.2f, std::log10(1.0f + mbps)));
    if (droneFrequency <= 0) droneFrequency = droneTarget;
}

void sfx(Sfx effect, int variant) {
    if (!ready) return;
    static const float pentatonic[] = {523.3f, 587.3f, 659.3f, 784.0f, 880.0f, 1046.5f, 1174.7f, 1318.5f, 1568.0f, 1760.0f};
    switch (effect) {
        case Sfx::Click:
            voice(Square, 1900, 1300, 0.025f, 0.10f, 0, 0.25f);
            break;
        case Sfx::Tab:
            voice(Square, 880, 880, 0.03f, 0.08f);
            voice(Square, 1320, 1320, 0.04f, 0.08f, 0.035f);
            break;
        case Sfx::Boot:
            for (int i = 0; i < 6; i++) voice(Square, pentatonic[i] / 2, pentatonic[i] / 2, 0.09f, 0.10f, i * 0.07f, 0.3f);
            voice(Sine, 110, 55, 0.8f, 0.25f, 0.42f);
            break;
        case Sfx::Ping:  // sonar
            voice(Sine, 1480, 1400, 0.9f, 0.18f);
            voice(Sine, 740, 700, 0.6f, 0.06f, 0.01f);
            break;
        case Sfx::Found:
            voice(Square, pentatonic[variant % 10], pentatonic[variant % 10] * 1.5f, 0.07f, 0.09f, 0, 0.125f);
            voice(Triangle, pentatonic[(variant + 2) % 10] * 2, pentatonic[(variant + 2) % 10] * 2, 0.05f, 0.06f, 0.05f);
            break;
        case Sfx::Chatter:  // random "data" chirps while probing
            for (int i = 0; i < 3; i++) {
                const float f = 1200.0f + randomUnit() * 2400.0f;
                voice(randomUnit() < 0.3f ? Noise : Square, f, f * (0.7f + randomUnit() * 0.6f), 0.012f + randomUnit() * 0.02f, 0.035f, i * 0.03f, 0.2f);
            }
            break;
        case Sfx::Done:
            voice(Square, 784, 784, 0.08f, 0.10f, 0.00f, 0.25f);
            voice(Square, 1046.5f, 1046.5f, 0.08f, 0.10f, 0.09f, 0.25f);
            voice(Square, 1568, 1568, 0.25f, 0.10f, 0.18f, 0.25f);
            voice(Triangle, 392, 392, 0.4f, 0.12f, 0.18f);
            break;
        case Sfx::Open:
            voice(Triangle, 600, 1800, 0.09f, 0.14f);
            voice(Square, 2400, 2400, 0.03f, 0.05f, 0.08f, 0.125f);
            break;
        case Sfx::Alert:
            voice(Saw, 220, 110, 0.35f, 0.16f);
            voice(Saw, 233, 116, 0.35f, 0.12f);
            break;
        case Sfx::Glitch:
            voice(Noise, 6000, 300, 0.10f, 0.12f);
            break;
        case Sfx::Type:
            voice(Noise, 9000, 4000, 0.008f, 0.05f);
            break;
    }
}
