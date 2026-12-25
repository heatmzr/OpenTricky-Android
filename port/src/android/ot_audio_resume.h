/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/* ot_audio_resume.h -- after the game sends "play" to the user's music app
 * (at a race start after the menu pause, after the Tricky pause, or when
 * "plays on" is chosen in the game's Options while in a menu), check
 * that the music really comes back. Android gives no answer to a media key,
 * so the only sign is another app's player showing up in its list.
 *
 *   - Our "play" sent: start watching.
 *   - Another app's music seen at any check, even for a moment: it came back
 *     (or the player is handling it themselves); stop watching.
 *   - Nothing within OT_RESUME_WAIT_MS: log it and send "play" once more.
 *     PLAY never pauses, so a repeat can't stop music that is playing.
 *   - Still nothing after the repeat: log it and leave the music alone.
 *     Never more than one repeat.
 *   - Watching ends without a repeat once the game leaves where the "play"
 *     went out (the race ends, a menu becomes a race, or the menu switch is
 *     set back to "pauses"; the caller says so through "still"). There the
 *     menu pause or the race start decides again.
 *
 * No SDL, JNI or Android here, so port/tests/audio_resume_test.c can check
 * the rule on a PC. */
#ifndef OT_AUDIO_RESUME_H
#define OT_AUDIO_RESUME_H

#include <stdint.h>

#define OT_RESUME_WAIT_MS 5000u

enum { OT_RESUME_IDLE, OT_RESUME_WAIT, OT_RESUME_BACK, OT_RESUME_REPEAT, OT_RESUME_GAVE_UP };

typedef struct {
    int      watching;   /* our "play" is out, no music seen since */
    int      repeated;   /* the one extra "play" has been sent */
    uint32_t since;      /* ms of the last "play" sent */
} ot_resume;

/* Our "play" has just been sent. */
static inline void ot_resume_sent(ot_resume *r, uint32_t now)
{
    r->watching = 1;
    r->repeated = 0;
    r->since = now;
}

/* Every check: playing = another app's music is in Android's list right now
 * (not debounced); still = the game is still where our "play" went out (see
 * above). Returns what happened:
 * IDLE (not watching), WAIT, BACK (seen, watching ends), REPEAT (send "play"
 * once more now), GAVE_UP (watching ends, nothing more is sent). */
static inline int ot_resume_step(ot_resume *r, uint32_t now, int playing, int still)
{
    if (!r->watching) return OT_RESUME_IDLE;
    if (playing) { r->watching = 0; return OT_RESUME_BACK; }
    if (!still) { r->watching = 0; return OT_RESUME_IDLE; }
    if ((uint32_t)(now - r->since) < OT_RESUME_WAIT_MS) return OT_RESUME_WAIT;
    if (!r->repeated) { r->repeated = 1; r->since = now; return OT_RESUME_REPEAT; }
    r->watching = 0;
    return OT_RESUME_GAVE_UP;
}

#endif
