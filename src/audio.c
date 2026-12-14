/* Z-Pong - synthesised sound effects. GPL v2. */
#include "audio.h"

#include <SDL3/SDL.h>
#include <math.h>

#define RATE 48000
#define VOICES 6

static SDL_AudioDeviceID device;
static SDL_AudioStream *voice[VOICES];
static int next_voice;
static bool muted;

void audio_init(void)
{
    const SDL_AudioSpec spec = { SDL_AUDIO_F32, 1, RATE };

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
        return;
    device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (!device)
        return;
    /* SDL mixes all streams bound to a device, so a few streams used in turn
       give simple polyphony. */
    for (int i = 0; i < VOICES; i++) {
        voice[i] = SDL_CreateAudioStream(&spec, &spec);
        if (voice[i])
            SDL_BindAudioStream(device, voice[i]);
    }
}

void audio_quit(void)
{
    for (int i = 0; i < VOICES; i++) {
        SDL_DestroyAudioStream(voice[i]);
        voice[i] = NULL;
    }
    if (device)
        SDL_CloseAudioDevice(device);
    device = 0;
}

void audio_set_muted(bool m)
{
    muted = m;
}

bool audio_muted(void)
{
    return muted;
}

void audio_beep(float freq, float freq_end, float duration, float volume, float delay)
{
    static float buf[RATE]; /* one second is plenty */
    int skip = (int)(delay * RATE), len = (int)(duration * RATE);
    float phase = 0.0f;
    SDL_AudioStream *s;

    if (!device || muted)
        return;
    s = voice[next_voice];
    next_voice = (next_voice + 1) % VOICES;
    if (!s)
        return;
    if (skip + len > RATE)
        len = RATE - skip;
    if (len <= 0)
        return;

    for (int i = 0; i < skip; i++)
        buf[i] = 0.0f;
    for (int i = 0; i < len; i++) {
        float t = (float)i / (float)len;
        float f = freq + (freq_end - freq) * t;
        float env = SDL_min((float)i / 96.0f, 1.0f) * expf(-4.5f * t) * (1.0f - t);
        float sine = sinf(phase);

        /* half sine, half square: soft, but still sounds like an arcade */
        buf[skip + i] = (sine * 0.5f + (sine >= 0.0f ? 0.25f : -0.25f)) * env * volume;
        phase += 2.0f * 3.14159265f * f / RATE;
    }
    SDL_ClearAudioStream(s);
    SDL_PutAudioStreamData(s, buf, (skip + len) * (int)sizeof(float));
}
