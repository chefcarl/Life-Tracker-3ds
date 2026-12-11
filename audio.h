/*
 * audio.h - sound for LifeTracker 3DS (ndsp).
 * Needs the DSP firmware dump (sdmc:/3ds/dspfirm.cdc); without it the app
 * simply runs silently.
 */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>

bool audio_init(void);          /* false if sound is unavailable */
void audio_exit(void);
void audio_set_enabled(bool on);
void audio_thock(float volume); /* a die hitting the table / a wall / another die */
void audio_win(void);           /* random winner sound */

#endif
