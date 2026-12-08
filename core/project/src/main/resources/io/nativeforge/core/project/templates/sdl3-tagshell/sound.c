/*
 * Sound effects, made on the fly: no sound files.
 *
 * A tiny synthesizer fills SDL3's audio stream from a callback. Each effect starts a few
 * voices: a waveform (square, triangle, saw or noise) whose pitch slides from one frequency to
 * another, with a short attack and an exponential decay, possibly after a delay so several
 * voices make an arpeggio or a burst of "data" chirps. The result goes through a soft clipper
 * and a light bit crusher for the 8-bit terminal flavour.
 */
#include "tagshell.h"

enum { WAVE_SQUARE, WAVE_TRIANGLE, WAVE_SAW, WAVE_NOISE, WAVE_SINE };

typedef struct {
    bool active;
    int wave;
    float from, to;  /* frequency in Hz, slid exponentially */
    float duty;      /* square: fraction of the period that is high */
    float volume;
    int delay;       /* samples before it starts */
    int length;      /* samples */
    int played;
    float phase;
    Uint32 noise;    /* noise generator state */
    float noise_value;
} Voice;

#define VOICES 24
#define RATE 44100

static SDL_AudioStream *stream;
static Voice voices[VOICES];
static bool enabled = true;
static Uint32 seed = 0x1234567;

static float frand(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) / 16777216.0f;
}

static float voice_sample(Voice *v)
{
    float t = (float)v->played / (float)v->length;
    float frequency = v->from * SDL_powf(v->to / v->from, t);
    v->phase += frequency / RATE;
    v->phase -= SDL_floorf(v->phase);
    float s;
    switch (v->wave) {
        case WAVE_SQUARE: s = v->phase < v->duty ? 1.0f : -1.0f; break;
        case WAVE_TRIANGLE: s = 4.0f * SDL_fabsf(v->phase - 0.5f) - 1.0f; break;
        case WAVE_SAW: s = 2.0f * v->phase - 1.0f; break;
        case WAVE_SINE: s = SDL_sinf(v->phase * 2.0f * SDL_PI_F); break;
        default: /* noise, resampled at the voice's frequency: high = hiss, low = crunch */
            if (v->phase < frequency / RATE) {
                v->noise = v->noise * 1103515245u + 12345u;
                v->noise_value = (float)((v->noise >> 16) & 0x7FFF) / 16384.0f - 1.0f;
            }
            s = v->noise_value;
            break;
    }
    int attack = RATE / 400;
    float envelope = v->played < attack ? (float)v->played / (float)attack : SDL_expf(-4.0f * t);
    return s * envelope * v->volume;
}

static void SDLCALL fill(void *userdata, SDL_AudioStream *s, int additional, int total)
{
    (void)userdata;
    (void)total;
    float buffer[512];
    int samples = additional / (int)sizeof(float);
    while (samples > 0) {
        int n = SDL_min(samples, (int)SDL_arraysize(buffer));
        for (int i = 0; i < n; i++) {
            float mix = 0;
            for (int k = 0; k < VOICES; k++) {
                Voice *v = &voices[k];
                if (!v->active) continue;
                if (v->delay > 0) {
                    v->delay--;
                    continue;
                }
                mix += voice_sample(v);
                if (++v->played >= v->length) v->active = false;
            }
            mix = mix / (1.0f + SDL_fabsf(mix)); /* soft clip */
            buffer[i] = SDL_floorf(mix * 48.0f) / 48.0f; /* bit crusher: a little grit */
        }
        SDL_PutAudioStreamData(s, buffer, n * (int)sizeof(float));
        samples -= n;
    }
}

void sound_init(void)
{
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 1, RATE};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, fill, NULL);
    if (stream == NULL) {
        SDL_Log("No sound: %s", SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(stream);
}

void sound_quit(void)
{
    if (stream) SDL_DestroyAudioStream(stream);
    stream = NULL;
}

void sound_enable(bool on) { enabled = on; }
bool sound_enabled(void) { return enabled; }

/* Starts a voice; the caller holds the stream lock. */
static void voice(int wave, float from, float to, float ms, float volume, float delay_ms, float duty)
{
    Voice *v = NULL;
    for (int i = 0; i < VOICES && v == NULL; i++) {
        if (!voices[i].active) v = &voices[i];
    }
    if (v == NULL) return; /* all busy: drop it, nobody will notice */
    SDL_zerop(v);
    v->active = true;
    v->wave = wave;
    v->from = from;
    v->to = to;
    v->duty = duty;
    v->volume = volume;
    v->length = SDL_max(1, (int)(ms * RATE / 1000.0f));
    v->delay = (int)(delay_ms * RATE / 1000.0f);
    v->noise = (Uint32)(frand() * 4294967295.0f) | 1;
}

void sfx(int effect)
{
    if (!enabled || stream == NULL) return;
    SDL_LockAudioStream(stream);
    switch (effect) {
        case SFX_KEY:
            voice(WAVE_NOISE, 9000, 6000, 18, 0.16f, 0, 0);
            voice(WAVE_SQUARE, 1800 + frand() * 600, 1200, 12, 0.05f, 0, 0.5f);
            break;
        case SFX_CLICK:
            voice(WAVE_SQUARE, 1400, 900, 35, 0.12f, 0, 0.25f);
            voice(WAVE_NOISE, 12000, 8000, 10, 0.1f, 0, 0);
            break;
        case SFX_TAB:
            voice(WAVE_SQUARE, 600, 1600, 60, 0.1f, 0, 0.125f);
            voice(WAVE_TRIANGLE, 1200, 2400, 50, 0.1f, 25, 0);
            break;
        case SFX_PING: /* sonar */
            voice(WAVE_SINE, 1320, 1250, 420, 0.22f, 0, 0);
            voice(WAVE_SINE, 1320, 1250, 300, 0.07f, 140, 0);
            break;
        case SFX_DETECT: /* rising arpeggio */
            for (int i = 0; i < 5; i++) voice(WAVE_SQUARE, 523.25f * SDL_powf(1.26f, (float)i), 523.25f * SDL_powf(1.26f, (float)i), 55, 0.12f, (float)i * 38, 0.25f);
            voice(WAVE_NOISE, 4000, 200, 160, 0.08f, 0, 0);
            break;
        case SFX_DATA: /* modem-ish chirps */
            for (int i = 0; i < 3; i++) {
                float f = 900 + frand() * 2600;
                voice(WAVE_SQUARE, f, f * (0.7f + frand() * 0.6f), 14 + frand() * 18, 0.06f, (float)i * 16, 0.5f);
            }
            break;
        case SFX_OK:
            voice(WAVE_SQUARE, 880, 880, 90, 0.13f, 0, 0.5f);
            voice(WAVE_SQUARE, 1318.5f, 1318.5f, 180, 0.13f, 90, 0.5f);
            voice(WAVE_TRIANGLE, 1760, 1760, 260, 0.1f, 90, 0);
            break;
        case SFX_FAIL:
            voice(WAVE_SAW, 220, 110, 320, 0.18f, 0, 0);
            voice(WAVE_SQUARE, 233, 116, 320, 0.1f, 0, 0.5f);
            voice(WAVE_NOISE, 600, 200, 200, 0.12f, 0, 0);
            break;
        case SFX_ALARM:
            voice(WAVE_SQUARE, 700, 1100, 110, 0.09f, 0, 0.5f);
            break;
        case SFX_ARM:
            voice(WAVE_TRIANGLE, 300, 1200, 140, 0.14f, 0, 0);
            voice(WAVE_SQUARE, 1200, 1200, 40, 0.07f, 150, 0.125f);
            voice(WAVE_SQUARE, 1200, 1200, 40, 0.07f, 230, 0.125f);
            break;
        case SFX_BOOT:
            voice(WAVE_SAW, 55, 110, 700, 0.12f, 0, 0);
            voice(WAVE_SQUARE, 220, 220, 120, 0.08f, 300, 0.5f);
            voice(WAVE_SQUARE, 330, 330, 120, 0.08f, 420, 0.5f);
            voice(WAVE_SQUARE, 440, 440, 300, 0.08f, 540, 0.5f);
            voice(WAVE_NOISE, 8000, 300, 500, 0.06f, 0, 0);
            break;
        case SFX_TYPE:
            voice(WAVE_SQUARE, 2600 + frand() * 900, 2000, 8, 0.035f, 0, 0.5f);
            break;
        case SFX_DENIED:
            voice(WAVE_SQUARE, 160, 160, 90, 0.14f, 0, 0.5f);
            voice(WAVE_SQUARE, 160, 160, 120, 0.14f, 130, 0.5f);
            break;
        default:
            break;
    }
    SDL_UnlockAudioStream(stream);
}
