/* Z-Pong - synthesised sound effects, no sample files needed. GPL v2. */
#ifndef ZPONG_AUDIO_H
#define ZPONG_AUDIO_H

#include <stdbool.h>

void audio_init(void); /* silently does nothing if there is no sound device */
void audio_quit(void);
void audio_set_muted(bool muted);
bool audio_muted(void);

/* A short beep: starts after `delay` seconds, glides from freq to freq_end. */
void audio_beep(float freq, float freq_end, float duration, float volume, float delay);

#endif
