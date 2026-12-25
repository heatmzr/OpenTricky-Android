/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_point.c -- pointing at the menus, or the stick? See ot_vr_point.h.
 * The numbers are starting points, to be tuned in a headset.
 */
#include "ot_vr_point.h"
#include <string.h>

#define STICK_USED  16384       /* half way, as ot_pad_source.c */
#define TRIG_DOWN   128
#define TRIG_UP     76
#define TRIG_REST   20          /* let go: the game may have it again */
#define TURN_MS     333u        /* a turn on purpose: this far within this long */
#define TURN_COS    0.99027f    /* 8 degrees */
#define STILL_COS   0.99863f    /* 3 degrees: the hand in use is at rest */
#define QUIET_MS    1000u       /* no stick or button for this long */
#define SAMPLE_MS   10u
#define REST_MS     150u        /* resting on a spot this long marks it */
#define REST_R      6.0f        /* menu units */
#define AGAIN_R     8.0f        /* the next mark needs a move this far */
#define KICK_R      10.0f       /* pulling the trigger nudges the aim this much */
#define DRAG_R      3.0f
#define GRIPS       0x0300      /* the grips arrive as White / Black: resting fingers, not a choice */

void ot_vr_point_init(OtVrPoint *s) { memset(s, 0, sizeof *s); s->hand = 1; s->was_blocked = 1; }

static int big(int v) { return v >= STICK_USED || v <= -STICK_USED; }
static float dist2(float ax, float ay, float bx, float by)
{
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

/* Keeps the hand's last aims; the smallest cosine between its aim now and
 * those of the last TURN_MS (1 = has not turned). */
static float turned(OtVrPoint *s, int h, const OtVrPointHand *p, uint32_t now)
{
    float least = 1.0f;
    int i, last = (s->ring_at[h] + OT_VRP_RING - 1) % OT_VRP_RING;
    if (!p->tracked) { s->ring_n[h] = 0; return 1.0f; }     /* found again: no turn */
    for (i = 0; i < s->ring_n[h]; i++) {
        int k = (s->ring_at[h] + OT_VRP_RING - 1 - i) % OT_VRP_RING;
        const float *d = s->ring[h][k];
        float c = d[0] * p->dir[0] + d[1] * p->dir[1] + d[2] * p->dir[2];
        if (now - s->ring_ms[h][k] > TURN_MS) break;
        if (c < least) least = c;
    }
    if (!s->ring_n[h] || now - s->ring_ms[h][last] >= SAMPLE_MS) {
        memcpy(s->ring[h][s->ring_at[h]], p->dir, sizeof p->dir);
        s->ring_ms[h][s->ring_at[h]] = now;
        s->ring_at[h] = (s->ring_at[h] + 1) % OT_VRP_RING;
        if (s->ring_n[h] < OT_VRP_RING) s->ring_n[h]++;
    }
    return least;
}

static void take(OtVrPoint *s, int hand)
{
    s->pointing = 1;
    s->hand = hand;
    s->shown = 0;               /* the rest starts afresh */
    s->drag = 0;
}

void ot_vr_point_step(OtVrPoint *s, const OtVrPointIn *in, OtVrPointOut *out)
{
    uint32_t now = in->now_ms;
    float turn[2];
    int edge[2], used, had = s->pointing && s->shown, h, show;

    memset(out, 0, sizeof *out);
    for (h = 0; h < 2; h++) {
        int was = s->down[h];
        s->down[h] = was ? in->hand[h].trigger > TRIG_UP : in->hand[h].trigger >= TRIG_DOWN;
        edge[h] = s->down[h] && !was;
        turn[h] = turned(s, h, &in->hand[h], now);
    }
    used = (in->buttons & ~GRIPS) != 0 || big(in->lx) || big(in->ly) || big(in->rx) || big(in->ry);
    if (used) { s->used_ms = now; s->used_any = 1; }
    /* what opened the menu may still be held: only a new press counts */
    if (!in->blocked && s->was_blocked) s->opened = 1;
    else if (used && !s->was_used) s->opened = 0;
    s->was_blocked = in->blocked;
    s->was_used = used;
    if (in->idle_beam && s->idle && !s->pointing && !used && !in->pad_in_charge && !in->blocked &&
        edge[s->idle_hand] && in->hand[s->idle_hand].tracked && in->hand[s->idle_hand].hit)
        take(s, s->idle_hand);          /* the beam was there to see: this pull chooses */

    if (in->pad_in_charge) {
        s->pointing = 0;
        s->was_pad = 1;
    } else if (used) {
        s->pointing = 0;
        s->was_pad = 0;
    } else {
        const OtVrPointHand *a = in->hand;
        int o = !s->hand;
        if (s->was_pad) {
            /* a trigger took over from the pad: the beam, not yet a choice */
            for (h = 0; h < 2; h++)
                if (s->down[h] && a[h].tracked && a[h].hit) { take(s, h); edge[h] = 0; s->mask[h] = 1; }
            s->was_pad = 0;
        }
        if (!s->pointing) {
            if (!s->used_any || now - s->used_ms >= QUIET_MS)
                for (h = 0; h < 2; h++)
                    if (!s->pointing && a[h].tracked && a[h].hit && turn[h] < TURN_COS &&
                        (turn[h] <= turn[!h] || !a[!h].tracked || !a[!h].hit)) take(s, h);
        } else if (!s->down[s->hand] && a[o].tracked && a[o].hit &&
                   (edge[o] || (turn[o] < TURN_COS && (turn[s->hand] > STILL_COS ||
                                                      !a[s->hand].tracked || !a[s->hand].hit)))) {
            take(s, o);         /* the other hand; its first pull only brings the beam */
            edge[o] = 0;
        }
    }

    h = s->hand;
    show = s->pointing && !in->blocked && in->hand[h].tracked && in->hand[h].hit;
    if (show) {
        float x = in->hand[h].mx, y = in->hand[h].my;
        if (!s->shown || dist2(x, y, s->rest_x, s->rest_y) > REST_R * REST_R) {
            s->rest_x = x; s->rest_y = y; s->rest_ms = now;
        }
        if (!s->shown) { s->sent = 0; s->drag = 0; }
        if (edge[h]) {
            /* the pull itself moves the aim: the spot that was marked counts */
            if (s->sent && dist2(x, y, s->sent_x, s->sent_y) <= KICK_R * KICK_R) { x = s->sent_x; y = s->sent_y; }
            out->event = OT_VRP_CLICK;
            s->drag = 1;
        } else if (s->drag && s->down[h]) {
            if (dist2(x, y, s->sent_x, s->sent_y) > DRAG_R * DRAG_R) out->event = OT_VRP_DRAG;
        } else {
            s->drag = 0;
            if (!s->down[h] && now - s->rest_ms >= REST_MS &&
                (!s->sent || dist2(x, y, s->sent_x, s->sent_y) > AGAIN_R * AGAIN_R)) out->event = OT_VRP_HOVER;
        }
        if (out->event) {
            out->ev_x = s->sent_x = x;
            out->ev_y = s->sent_y = y;
            s->sent = 1;
        }
    }
    /* Taken over by the stick, a button or a pad, or a panel came up: what
     * the pointer had started stops. Aiming away lets a choice finish. */
    out->cancel = had && (!s->pointing || in->blocked);
    s->shown = show;
    if (!show) s->drag = 0;

    /* The pointer's trigger stays the pointer's until it is let go. */
    for (h = 0; h < 2; h++) {
        if (show && h == s->hand) s->mask[h] = 1;
        else if (in->hand[h].trigger <= TRIG_REST) s->mask[h] = 0;
    }
    out->show = show;
    out->hand = s->hand;
    s->idle = 0;
    if (in->idle_beam && !s->pointing && !used && !in->pad_in_charge && !s->was_pad && !in->blocked &&
        (s->opened || !s->used_any || now - s->used_ms >= QUIET_MS)) {
        const OtVrPointHand *a = in->hand;
        h = a[s->hand].tracked && a[s->hand].hit ? s->hand : !s->hand;
        if (a[h].tracked && a[h].hit && !(s->down[h] && !s->mask[h])) {
            out->idle = s->idle = 1;
            out->hand = s->idle_hand = h;
            s->mask[h] = 1;             /* a light pull is already the beam's */
        }
    }
    for (h = 0; h < 2; h++) out->mask[h] = s->mask[h];
}
