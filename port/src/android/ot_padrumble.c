/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_padrumble.c -- one rumble state per controller (see ot_padrumble.h).
 * Plain C, no SDL: port/android/tests/test_padrumble.c runs it on the PC.
 * The caller holds its own lock.
 */
#include "ot_padrumble.h"

typedef struct { int used, id, lo, hi; unsigned t; } Slot;
static Slot s_slot[OT_PADRUMBLE_PADS];

static Slot *slot(int id, int make)
{
    int i, old = 0;
    for (i = 0; i < OT_PADRUMBLE_PADS; i++) if (s_slot[i].used && s_slot[i].id == id) return &s_slot[i];
    if (!make) return 0;
    for (i = 0; i < OT_PADRUMBLE_PADS; i++) if (!s_slot[i].used) break;
    if (i == OT_PADRUMBLE_PADS) {                /* all taken: reuse the quietest for longest */
        for (i = 1; i < OT_PADRUMBLE_PADS; i++) if (s_slot[i].t < s_slot[old].t) old = i;
        i = old;
    }
    s_slot[i].used = 1; s_slot[i].id = id; s_slot[i].lo = s_slot[i].hi = -1; s_slot[i].t = 0;
    return &s_slot[i];
}

int ot_padrumble_should_send(int id, int lo, int hi, unsigned now)
{
    Slot *s = slot(id, 1);
    int send = lo != s->lo || hi != s->hi || ((lo | hi) && now - s->t > 4000u);
    if (send) { s->lo = lo; s->hi = hi; s->t = now; }
    return send;
}

void ot_padrumble_forget(int id)
{
    Slot *s = slot(id, 0);
    if (s) s->used = 0;
}
