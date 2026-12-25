/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/* ot_audio_mix.h -- the game's sound next to a music app (Android phone
 * build, OT_PHONE). See ot_audio_mix.c and docs/android/MUSIC-MIXING.md. */
#ifndef OT_AUDIO_MIX_H
#define OT_AUDIO_MIX_H

/* Once per frame, on the game's thread (the swap hook in ot_phone.c). */
void ot_audio_mix_frame(void);
/* Your own music in the menus: 1 plays on, 0 paused (OT_MUSIC_MENUS). From now
 * on; the caller keeps the choice. On the game's thread. */
void ot_audio_mix_set_menus_play(int play);
int  ot_audio_mix_menus_play(void);

#endif
