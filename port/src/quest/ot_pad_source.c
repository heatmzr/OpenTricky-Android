/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_pad_source.c -- Touch controllers or a Bluetooth pad. See ot_pad_source.h.
 */
#include "ot_pad_source.h"
#include <string.h>

#define PAD_LTHUMB 0x0040
#define PAD_RTHUMB 0x0080
#define STICK_USED 16384        /* half way */
#define TRIG_USED  64           /* a quarter */
#define CHORD_MS   1000

void ot_pad_source_init(OtPadSource *s)
{
    memset(s, 0, sizeof *s);
    s->src = OT_SRC_TOUCH;
}

static int big(int v) { return v >= STICK_USED || v <= -STICK_USED; }

int ot_pad_state_used(const OtPadState *p)
{
    if (!p) return 0;
    return p->buttons != 0 || p->lt >= TRIG_USED || p->rt >= TRIG_USED ||
           big(p->lx) || big(p->ly) || big(p->rx) || big(p->ry);
}

int ot_pad_source_step(OtPadSource *s, int pad_on, const OtPadState *pad, const OtPadState *touch)
{
    int was = s->src;
    int pad_used = pad_on && ot_pad_state_used(pad);
    int touch_used = ot_pad_state_used(touch);

    if (!pad_on) {
        s->src = OT_SRC_TOUCH;
    } else if (!s->had_pad) {
        s->src = OT_SRC_PAD;                /* just connected: it takes over */
    } else if (pad_used && !touch_used) {
        s->src = OT_SRC_PAD;
    } else if (touch_used && !pad_used) {
        s->src = OT_SRC_TOUCH;
    }                                       /* both or neither: no change */
    s->had_pad = pad_on;
    if (s->src != was) s->switches++;
    return s->src;
}

int ot_pad_pick(int cur, int n, const int *on, const OtPadState *st)
{
    int i, first = -1;
    if (cur >= 0 && cur < n && on[cur] && ot_pad_state_used(&st[cur])) return cur;
    for (i = 0; i < n; i++) {
        if (!on[i]) continue;
        if (first < 0) first = i;
        if (ot_pad_state_used(&st[i])) return i;
    }
    return cur >= 0 && cur < n && on[cur] ? cur : first;
}

int ot_pad_chord_step(OtPadSource *s, OtPadState *pad, uint32_t now_ms)
{
    const uint16_t both = PAD_LTHUMB | PAD_RTHUMB;
    if (pad && (pad->buttons & both) == both) {
        pad->buttons &= (uint16_t)~both;
        if (!s->chord_down) { s->chord_down = 1; s->chord_since = now_ms; s->chord_fired = 0; }
        if (!s->chord_fired && now_ms - s->chord_since >= CHORD_MS) { s->chord_fired = 1; return 1; }
        return 0;
    }
    s->chord_down = 0;
    s->chord_fired = 0;
    return 0;
}

static int has_ci(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++) {
        size_t i;
        for (i = 0; i < n; i++) {
            char a = s[i], b = w[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (!a || a != b) break;
        }
        if (i == n) return 1;
    }
    return 0;
}

int ot_pad_name_is_touch(const char *name)
{
    if (!name) return 0;
    return has_ci(name, "oculus") || has_ci(name, "quest") || has_ci(name, "touch controller") ||
           has_ci(name, "touch plus") || has_ci(name, "touch pro");
}
