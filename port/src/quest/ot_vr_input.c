/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_vr_input.c -- Touch controllers -> the game's Xbox pad. See ot_vr_input.h.
 */
#include "ot_vr_input.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* XInput button bits (win32_compat.h; repeated so this file needs no Win32) */
#define PAD_DUP    0x0001
#define PAD_DDOWN  0x0002
#define PAD_DLEFT  0x0004
#define PAD_DRIGHT 0x0008
#define PAD_START  0x0010
#define PAD_BACK   0x0020
#define PAD_LTHUMB 0x0040
#define PAD_RTHUMB 0x0080
#define PAD_LSHLDR 0x0100   /* White = L1 */
#define PAD_RSHLDR 0x0200   /* Black = R1 */
#define PAD_A      0x1000
#define PAD_B      0x2000
#define PAD_X      0x4000
#define PAD_Y      0x8000

void ot_vr_config_default(OtVrConfig *c)
{
    c->deadzone = 0.15f;
    c->game_deadzone = 0.3805f;
    c->axis_deadzone = 0.15f;
    c->grab_on = 0.60f;
    c->grab_off = 0.40f;
    c->rotate_threshold = 0.35f;
    c->rotate_mode = OT_VR_ROTATE_WINDOW;
    c->air_window_ms = 1500;
    c->reset_hold_ms = 600;
    c->pick_hold_ms = 350;
    c->pulse_ms = 100;
    c->motion_steer = 0;
    c->steer_deg = 35.0f;
    c->steer_dz_deg = 4.0f;
    c->motion_spin = 0;
    c->spin_dz_deg = 20.0f;
    c->spin_full_deg = 45.0f;
    c->smooth_ms = 70.0f;
    c->air_latch = 1;
    c->air_latch_ms = 500u;
    c->flip_snap = 1;
    c->flip_snap_min = 0.5f;
    c->flip_hold_ms = 0u;
    c->flip_buzz = 1;
    c->stick_dpad = 1;
    c->crouch_lift_y = 1;
    c->wind_guard = 1;
    c->tilt_grab = 0;
    c->tilt_grab_deg = 25.0f;
    c->motion_blend = 1.0f;
    c->tilt_brake = 0;
    c->brake_deg = 30.0f;
    c->motion_rail = 1;
}

static float envf(const char *name, float def, float lo, float hi)
{
    const char *e = getenv(name);
    float v;
    if (!e || !*e) return def;
    v = (float)atof(e);
    return (v < lo || v > hi) ? def : v;
}

void ot_vr_config_from_env(OtVrConfig *c)
{
    const char *r = getenv("OT_VR_ROTATE");
    const char *scheme = getenv("OT_VR_SCHEME");
    /* a scheme first: it sets defaults the single variables below override */
    if (scheme && !strcmp(scheme, "blur")) c->motion_steer = c->motion_spin = c->tilt_grab = c->tilt_brake = 1;
    c->tilt_brake = envf("OT_VR_TILT_BRAKE", (float)c->tilt_brake, 0.0f, 1.0f) >= 0.5f;
    c->brake_deg = envf("OT_VR_TILT_BRAKE_DEG", c->brake_deg, 5.0f, 80.0f);
    c->motion_rail = envf("OT_VR_MOTION_RAIL", (float)c->motion_rail, 0.0f, 1.0f) >= 0.5f;
    c->motion_blend = envf("OT_VR_MOTION_BLEND", c->motion_blend, 0.0f, 1.0f);
    c->tilt_grab = envf("OT_VR_TILT_GRAB", (float)c->tilt_grab, 0.0f, 1.0f) >= 0.5f;
    c->tilt_grab_deg = envf("OT_VR_TILT_GRAB_DEG", c->tilt_grab_deg, 5.0f, 80.0f);
    c->deadzone = envf("OT_VR_DEADZONE", c->deadzone, 0.0f, 0.9f);
    c->game_deadzone = envf("OT_VR_GAME_DEADZONE", c->game_deadzone, 0.0f, 0.9f);
    c->axis_deadzone = envf("OT_VR_AXIS_DEADZONE", c->axis_deadzone, 0.0f, 0.9f);
    c->grab_on = envf("OT_VR_GRAB_ON", c->grab_on, 0.05f, 1.0f);
    c->grab_off = envf("OT_VR_GRAB_OFF", c->grab_off, 0.0f, c->grab_on);
    c->rotate_threshold = envf("OT_VR_ROTATE_THRESHOLD", c->rotate_threshold, 0.0f, 1.0f);
    c->air_window_ms = (uint32_t)envf("OT_VR_AIR_WINDOW_MS", (float)c->air_window_ms, 0.0f, 10000.0f);
    c->reset_hold_ms = (uint32_t)envf("OT_VR_RESET_HOLD_MS", (float)c->reset_hold_ms, 100.0f, 5000.0f);
    c->pick_hold_ms = (uint32_t)envf("OT_VR_PICK_HOLD_MS", (float)c->pick_hold_ms, 100.0f, 5000.0f);
    c->motion_steer = envf("OT_VR_MOTION_STEER", (float)c->motion_steer, 0.0f, 1.0f) >= 0.5f;
    c->steer_deg = envf("OT_VR_MOTION_STEER_DEG", c->steer_deg, 5.0f, 90.0f);
    c->steer_dz_deg = envf("OT_VR_MOTION_STEER_DZ", c->steer_dz_deg, 0.0f, 30.0f);
    c->motion_spin = envf("OT_VR_MOTION_SPIN", (float)c->motion_spin, 0.0f, 1.0f) >= 0.5f;
    c->spin_dz_deg = envf("OT_VR_MOTION_SPIN_DZ", c->spin_dz_deg, 2.0f, 90.0f);
    c->spin_full_deg = envf("OT_VR_MOTION_SPIN_FULL", c->spin_full_deg, 5.0f, 180.0f);
    c->smooth_ms = envf("OT_VR_MOTION_SMOOTH_MS", c->smooth_ms, 0.0f, 500.0f);
    c->air_latch = envf("OT_VR_AIR_LATCH", (float)c->air_latch, 0.0f, 1.0f) >= 0.5f;
    c->air_latch_ms = (unsigned)envf("OT_VR_AIR_LATCH_MS", (float)c->air_latch_ms, 0.0f, 5000.0f);
    c->flip_snap = envf("OT_VR_FLIP_SNAP", (float)c->flip_snap, 0.0f, 1.0f) >= 0.5f;
    c->flip_snap_min = envf("OT_VR_FLIP_SNAP_MIN", c->flip_snap_min, 0.1f, 1.0f);
    if (envf("OT_VR_FLIP_HOLD", c->flip_hold_ms ? 1.0f : 0.0f, 0.0f, 1.0f) >= 0.5f)
        c->flip_hold_ms = (unsigned)envf("OT_VR_FLIP_HOLD_MS", 180.0f, 20.0f, 1000.0f);
    else
        c->flip_hold_ms = 0u;
    c->flip_buzz = envf("OT_VR_FLIP_BUZZ", (float)c->flip_buzz, 0.0f, 1.0f) >= 0.5f;
    c->stick_dpad = envf("OT_VR_STICK_DPAD", (float)c->stick_dpad, 0.0f, 1.0f) >= 0.5f;
    c->wind_guard = envf("OT_VR_WIND_GUARD", (float)c->wind_guard, 0.0f, 1.0f) >= 0.5f;
    c->crouch_lift_y = envf("OT_VR_CROUCH_LIFT_Y", (float)c->crouch_lift_y, 0.0f, 1.0f) >= 0.5f;
    if (r && !strcmp(r, "always")) c->rotate_mode = OT_VR_ROTATE_ALWAYS;
    else if (r && !strcmp(r, "off")) c->rotate_mode = OT_VR_ROTATE_OFF;
    else if (r && !strcmp(r, "window")) c->rotate_mode = OT_VR_ROTATE_WINDOW;
}

void ot_vr_adapter_init(OtVrAdapter *a, const OtVrConfig *c)
{
    memset(a, 0, sizeof *a);
    if (c) a->cfg = *c; else ot_vr_config_default(&a->cfg);
}

void ot_vr_adapter_release(OtVrAdapter *a)
{
    int i;
    a->menu_held = a->picker_open = 0;     /* an open picker closes, nothing applied */
    for (i = 0; i < VRI_COUNT; i++) a->need_neutral[i] = 1;
    memset(a->grab_on, 0, sizeof a->grab_on);
    memset(a->prev, 0, sizeof a->prev);
    a->a_held = 0;
    a->a_released_once = 0;             /* no rotation window carried over */
    a->y_down_ms = 0;
    a->y_hold_fired = 0;
    a->pulse_y_until = a->pulse_back_until = a->pulse_start_until = 0;
    a->steer_live = 0;
    a->steer_s = 0.0f;
    a->spin_have_ref = 0;
    a->spin_on[0] = a->spin_on[1] = 0;
    a->spin_x = a->spin_y = 0.0f;
    a->latched = a->latch_done = 0;
    a->prev_rider = 0;
    a->hold_dir = 0;
    a->wind_buzzed = 0;
    a->tg_have_ref = a->tg_dir = 0;
    a->brake_s = 0.0f;
}

/* Tilt grabs (OT_VR_TILT_GRAB, SSX Blur's "Z + tilt"): in the air with the
 * left grip held, the left hand's tilt against its pose when the grip was
 * taken picks the grab button: 0 level / roll left = L1 (the grip's own),
 * 1 tip forward = R1, 2 tip back = R2, 3 roll right = L2. Returns the pick,
 * or -1 when the option is off or does not apply (plain L1 then). */
static float wrap180(float d);
static int tilt_grab_step(OtVrAdapter *a, const OtVrRaw *in, int lgrip)
{
    const OtVrConfig *c = &a->cfg;
    float yaw, pitch, roll, dp, dr;
    int air = in->rider == OT_VR_RIDER_AIR || in->rider == OT_VR_RIDER_LIFTOFF;
    int dir;
    if (!c->tilt_grab || !lgrip || !air || in->in_menu || !in->active[0] || !in->hand_valid[0]) {
        a->tg_have_ref = 0;
        a->tg_dir = 0;
        return -1;
    }
    ot_vr_hand_yaw_pitch_deg(in->hand_q[0], &yaw, &pitch);
    roll = ot_vr_hand_roll_deg(in->hand_q[0]);
    if (!a->tg_have_ref) {
        a->tg_have_ref = 1;
        a->tg_ref_pitch = pitch;
        a->tg_ref_roll = roll;
        a->tg_dir = 0;
    }
    dp = -(pitch - a->tg_ref_pitch);            /* + = tipped forward (as the spin's flip axis) */
    dr = wrap180(roll - a->tg_ref_roll);
    dir = 0;
    if (fabsf(dp) >= c->tilt_grab_deg && fabsf(dp) >= fabsf(dr)) dir = dp > 0.0f ? 1 : 2;
    else if (dr >= c->tilt_grab_deg) dir = 3;
    if (dir != a->tg_dir) {
        a->tg_dir = dir;
        a->tick_hand = 0;                       /* a buzz on the left hand: the pick changed */
        a->tick_seq++;
    }
    return dir;
}

/* Radial deadzone with the remaining travel rescaled to 0..1. */
static void deadzone(float dz, float *x, float *y)
{
    float m = sqrtf(*x * *x + *y * *y);
    float s;
    if (m <= dz || m <= 0.0f) { *x = *y = 0.0f; return; }
    s = (m - dz) / (1.0f - dz);
    if (s > 1.0f) s = 1.0f;
    *x = *x / m * s;
    *y = *y / m * s;
}

/* The game reads |axis| < 0.3805 as 0 (Input_ReadAnalogMask 0x0A8550,
 * docs/re/notes/crouch-steer.md). On top of our radial dead zone that left
 * about the first half of the throw doing nothing, then the turn jumped in
 * (players found steering and flips felt worse than on the
 * DualSense). Each axis now gets a small dead zone of its own and the rest
 * maps to just past the game's, so the first movement already turns, and a
 * hard right with a little up stays pure X: no flip by accident. Same as the
 * phone's touch stick (port/src/android/ot_touch.c stick_value). */
static float past_game_deadzone(float v, float axis_dz, float game_dz)
{
    float u = fabsf(v), o;
    if (game_dz <= 0.0f) return v;
    if (u <= axis_dz) return 0.0f;
    o = game_dz + 0.005f + (1.0f - game_dz - 0.005f) * (u - axis_dz) / (1.0f - axis_dz);
    if (o > 1.0f) o = 1.0f;
    return v < 0 ? -o : o;
}

/* F1 (vr-flips.md, section 3): a push of at least min within 30 degrees of
 * vertical is a pure flip (y = +-1, x = 0), within 30 degrees of horizontal a
 * pure spin (x = +-1, y = 0), else both at full (a deliberate cork). Below
 * min nothing changes (the game ignores it as rotation anyway). keep_x: only
 * Y snaps; X stays as it is (the crouch, where X also steers). */
static void flip_snap(float *x, float *y, float min, int keep_x)
{
    float ax = fabsf(*x), ay = fabsf(*y);
    float sx = *x < 0.0f ? -1.0f : 1.0f, sy = *y < 0.0f ? -1.0f : 1.0f;
    const float t30 = 0.57735027f;          /* tan 30 */
    if (ax * ax + ay * ay < min * min) return;
    if (ax <= ay * t30) {                   /* near vertical: flip */
        *y = sy;
        if (!keep_x) *x = 0.0f;
    } else if (ay <= ax * t30) {            /* near horizontal: spin */
        if (!keep_x) { *x = sx; *y = 0.0f; }
    } else {                                /* the diagonal: both */
        *y = sy;
        if (!keep_x) *x = sx;
    }
}

/* The wind-up in the crouch is analog, so a little of the other axis is stored
 * too and comes out as a cork. A real pad's 0.3805 dead zone drops it up to 22
 * degrees off; here the lifts past that dead zone let it in from 9 degrees.
 * Within 30 degrees of sideways: a spin, no flip wound. Within 30 degrees of
 * up / down: a flip at full. Between: both, the flip as far as it is pushed,
 * as on a pad. Returns 1 when X must stay unlifted (a flip, no spin with it). */
static int wind_guard(float *x, float *y, float min, int keep_x)
{
    float ax = fabsf(*x), ay = fabsf(*y);
    const float t30 = 0.57735027f;          /* tan 30 */
    const int firm = ax * ax + ay * ay >= min * min;
    if (ay <= ax * t30) {
        *y = 0.0f;
        if (firm && !keep_x) *x = *x < 0.0f ? -1.0f : 1.0f;
        return 0;
    }
    if (!firm) return 0;
    if (ax <= ay * t30) {
        *y = *y < 0.0f ? -1.0f : 1.0f;
        if (!keep_x) *x = 0.0f;
        return 1;
    }
    if (!keep_x) *x = *x < 0.0f ? -1.0f : 1.0f;
    return 0;
}

/* ── motion (docs/re/notes/vr-motion-controls.md §3, rows 1 and 2) ───── */

#define RAD2DEG 57.29578f

/* v rotated by the unit quaternion q (x, y, z, w) */
static void qrot(const float *q, const float *v, float *o)
{
    float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    o[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    o[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The hand's roll about its own forward axis, against gravity, in degrees:
 * the right side down = positive (a right turn). */
float ot_vr_hand_roll_deg(const float *q)
{
    static const float vx[3] = { 1, 0, 0 };
    float r[3];
    qrot(q, vx, r);
    return -asinf(clampf(r[1], -1.0f, 1.0f)) * RAD2DEG;
}

/* The hand's heading (right = positive) and tip (up = positive), degrees. */
void ot_vr_hand_yaw_pitch_deg(const float *q, float *yaw, float *pitch)
{
    static const float vf[3] = { 0, 0, -1 };
    float f[3];
    qrot(q, vf, f);
    *yaw = atan2f(f[0], -f[2]) * RAD2DEG;
    *pitch = asinf(clampf(f[1], -1.0f, 1.0f)) * RAD2DEG;
}

/* A motion value 0..1 (signed) to an axis already past the game's dead
 * zone: the first bit of motion moves the rider. */
static float lift(float v, float game_dz)
{
    float u = fabsf(v), o;
    if (u < 0.001f) return 0.0f;
    if (game_dz <= 0.0f) return v;
    o = game_dz + 0.005f + (1.0f - game_dz - 0.005f) * clampf(u, 0.0f, 1.0f);
    return v < 0 ? -o : o;
}

static float wrap180(float d)
{
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

static void motion_step(OtVrAdapter *a, const OtVrRaw *in, uint32_t now_ms)
{
    const OtVrConfig *c = &a->cfg;
    float dt = a->last_ms ? (float)(now_ms - a->last_ms) : 0.0f, k;
    a->last_ms = now_ms ? now_ms : 1u;
    if (dt > 100.0f) dt = 100.0f;
    k = c->smooth_ms > 0.0f ? 1.0f - expf(-dt / c->smooth_ms) : 1.0f;

    /* re-zero the steering roll on a recentre (the hand at rest then) */
    if (!a->have_recenter) { a->have_recenter = 1; a->recenter_seen = in->recenter; }
    else if (in->recenter != a->recenter_seen) {
        a->recenter_seen = in->recenter;
        if (in->hand_valid[0]) {
            float yw, pt;
            a->steer_zero = ot_vr_hand_roll_deg(in->hand_q[0]);
            ot_vr_hand_yaw_pitch_deg(in->hand_q[0], &yw, &pt);
            a->brake_zero = pt;
        }
        a->steer_ticked = 0;
    }

    /* row 1: left-hand roll steers, riding on the ground only (not in the
     * charge, where X also winds a spin, nor in the air) */
    a->steer_live = c->motion_steer && in->active[0] && in->hand_valid[0] && !in->in_menu &&
                    in->rider == OT_VR_RIDER_GROUND && !a->a_held;
    if (a->steer_live) {
        float d = ot_vr_hand_roll_deg(in->hand_q[0]) - a->steer_zero, u = fabsf(d), t = 0.0f;
        if (u > c->steer_dz_deg && c->steer_deg > c->steer_dz_deg)
            t = clampf((u - c->steer_dz_deg) / (c->steer_deg - c->steer_dz_deg), 0.0f, 1.0f) * (d < 0 ? -1.0f : 1.0f);
        a->steer_s += (t - a->steer_s) * k;
        if (!a->steer_ticked) { a->steer_ticked = 1; a->tick_hand = 0; a->tick_seq++; }
    } else {
        a->steer_s = 0.0f;
    }
    /* tilt brake: riding on the ground (the steering gate, without needing
     * motion steering on); the left hand tipped back (nose up) past brake_deg */
    if (c->tilt_brake && in->active[0] && in->hand_valid[0] && !in->in_menu &&
        in->rider == OT_VR_RIDER_GROUND && !a->a_held) {
        float yw, pt, t = 0.0f, d;
        ot_vr_hand_yaw_pitch_deg(in->hand_q[0], &yw, &pt);
        d = pt - a->brake_zero;
        if (d > c->brake_deg) t = clampf((d - c->brake_deg) / 20.0f, 0.0f, 1.0f);
        a->brake_s += (t - a->brake_s) * k;
        if (t == 0.0f && a->brake_s < 0.02f) a->brake_s = 0.0f;
    } else {
        a->brake_s = 0.0f;
    }

    /* row 2: right-hand twist (heading) spins, tip flips (forward = front
     * flip, stick up), against the hand's pose when the rotation began: A
     * pressed, or leaving the ground */
    if (c->motion_spin && in->active[1] && in->hand_valid[1] && !in->in_menu &&
        (a->a_held || in->rider == OT_VR_RIDER_AIR || in->rider == OT_VR_RIDER_LIFTOFF ||
         (c->motion_rail && in->rider == OT_VR_RIDER_RAIL))) {
        float yaw, pitch, d[2], t[2];
        int i, was = a->spin_on[0] || a->spin_on[1];
        ot_vr_hand_yaw_pitch_deg(in->hand_q[1], &yaw, &pitch);
        if (a->spin_have_ref && a->spin_on_rail != (in->rider == OT_VR_RIDER_RAIL)) {
            a->spin_have_ref = 0;               /* onto or off a rail: start from the hand as it is */
            was = 0;
        }
        if (!a->spin_have_ref) {
            a->spin_on_rail = in->rider == OT_VR_RIDER_RAIL;
            a->spin_have_ref = 1;
            a->spin_ref[0] = yaw;
            a->spin_ref[1] = pitch;
            a->spin_on[0] = a->spin_on[1] = 0;
            a->spin_x = a->spin_y = 0.0f;
        }
        d[0] = wrap180(yaw - a->spin_ref[0]);
        d[1] = -(pitch - a->spin_ref[1]);
        for (i = 0; i < 2; i++) {
            float u = fabsf(d[i]);
            if (a->spin_on[i]) { if (u < 0.75f * c->spin_dz_deg) a->spin_on[i] = 0; }
            else if (u >= c->spin_dz_deg) a->spin_on[i] = 1;
            t[i] = a->spin_on[i] ? clampf((u - 0.75f * c->spin_dz_deg) / c->spin_full_deg, 0.0f, 1.0f) *
                                   (d[i] < 0 ? -1.0f : 1.0f) : 0.0f;
        }
        a->spin_x += (t[0] - a->spin_x) * k;
        a->spin_y += (t[1] - a->spin_y) * k;
        if (!a->spin_on[0]) a->spin_x = 0.0f;
        if (!a->spin_on[1]) a->spin_y = 0.0f;
        if (in->rider == OT_VR_RIDER_RAIL && !a->a_held) { a->spin_on[1] = 0; a->spin_y = 0.0f; }   /* rail: spins only */
        if (!was && (a->spin_on[0] || a->spin_on[1])) { a->tick_hand = 1; a->tick_seq++; }
    } else {
        a->spin_have_ref = 0;
        a->spin_on[0] = a->spin_on[1] = 0;
        a->spin_x = a->spin_y = 0.0f;
    }
}
static int16_t to_axis(float v)
{
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return (int16_t)lrintf(v * 32767.0f);
}

/* After a release, an input acts again only once it has been seen up. */
static int gate(OtVrAdapter *a, int which, int down)
{
    if (a->need_neutral[which]) {
        if (!down) a->need_neutral[which] = 0;
        return 0;
    }
    return down;
}

static int hysteresis(int *state, float v, float on, float off)
{
    if (*state) { if (v < off) *state = 0; }
    else        { if (v >= on) *state = 1; }
    return *state;
}

/* 0 means "not set": without that check an unset deadline reads as pending
 * once the clock passes 2^31 ms (about 25 days awake). */
static int time_before(uint32_t now, uint32_t until) { return until != 0 && (int32_t)(until - now) > 0; }

void ot_vr_adapter_step(OtVrAdapter *a, const OtVrRaw *in, uint32_t now_ms, OtXrPad *out)
{
    const OtVrConfig *c = &a->cfg;
    int a_dn, b_dn, x_dn, y_dn, lc_dn, rc_dn, menu_dn;
    int g[4], gv[4];
    float lx, ly, rx, ry, slx, sly;
    int rotating, takeover, i, closed = 0, x_plain = 0;

    memset(out, 0, sizeof *out);
    if (!in->active[0] && !in->active[1]) {
        /* keep a pending Start pulse alive through the release (the pause
         * on focus loss goes its own way: ot_xr.c, poll_events) */
        uint32_t start_until = a->pulse_start_until;
        ot_vr_adapter_release(a);
        if (time_before(now_ms, start_until)) {
            a->pulse_start_until = start_until;
            out->buttons |= PAD_START;
        }
        return;
    }

    a_dn    = gate(a, VRI_A,      in->a);
    b_dn    = gate(a, VRI_B,      in->b);
    x_dn    = gate(a, VRI_X,      in->x);
    y_dn    = gate(a, VRI_Y,      in->y);
    lc_dn   = gate(a, VRI_LCLICK, in->lclick);
    rc_dn   = gate(a, VRI_RCLICK, in->rclick);
    menu_dn = gate(a, VRI_MENU,   in->menu);

    gv[0] = hysteresis(&a->grab_on[0], in->lgrip, c->grab_on, c->grab_off);
    gv[1] = hysteresis(&a->grab_on[1], in->ltrig, c->grab_on, c->grab_off);
    gv[2] = hysteresis(&a->grab_on[2], in->rgrip, c->grab_on, c->grab_off);
    gv[3] = hysteresis(&a->grab_on[3], in->rtrig, c->grab_on, c->grab_off);
    g[0] = gate(a, VRI_LGRIP, gv[0]);
    g[1] = gate(a, VRI_LTRIG, gv[1]);
    g[2] = gate(a, VRI_RGRIP, gv[2]);
    g[3] = gate(a, VRI_RTRIG, gv[3]);

    /* ââ buttons held through âââââââââââââââââââââââââââââââââââââââ */
    if (a_dn)              out->buttons |= PAD_A;
    /* B: Back in the menus (Xbox B, FE code 0x63, docs/re back-and-fov.md);
     * Square (boost / tweak) in a race. In the menus X gives Square. */
    if (b_dn)              out->buttons |= in->in_menu ? PAD_B : PAD_X;
    if (x_dn && in->in_menu) { out->buttons |= PAD_X; x_dn = 0; }
    /* both sticks clicked: the view-mode combo, not L3 nor Start */
    if (lc_dn && rc_dn) {
        if (!a->both_held) { a->both_held = 1; a->both_fired = 0; a->both_down_ms = now_ms; }
        if (!a->both_fired && now_ms - a->both_down_ms >= 1000u) { a->both_fired = 1; a->mode_cycles++; }
        a->rc_pending = 0;
    } else if (!lc_dn && !rc_dn) {
        a->both_held = 0;
    }
    if (a->both_held) lc_dn = 0;
    if (x_dn || lc_dn)     out->buttons |= PAD_LTHUMB;     /* L3: cancel the charge */
    /* Menu: tap = Start, hold = the view-mode picker (ot_vr_input.h) */
    if (menu_dn && !a->menu_held) { a->menu_held = 1; a->menu_down_ms = now_ms; a->picker_open = 0; a->pick = -1; a->pick_sticks = 0; }
    if (menu_dn && !a->picker_open && now_ms - a->menu_down_ms >= c->pick_hold_ms) a->picker_open = 1;
    if (menu_dn && a->picker_open) {
        float px = in->active[1] ? in->rx : 0.0f, py = in->active[1] ? in->ry : 0.0f;
        float qx = in->active[0] ? in->lx : 0.0f, qy = in->active[0] ? in->ly : 0.0f;
        int which = 2;
        if (qx * qx + qy * qy > px * px + py * py) { px = qx; py = qy; which = 1; }
        if (px * px + py * py >= 0.36f) {          /* past 0.6 of the way: the direction picks */
            a->pick_sticks |= which;
            if (fabsf(py) >= fabsf(px)) a->pick = py > 0.0f ? 0 : 2;   /* up flat, down chase */
            else a->pick = px > 0.0f ? 1 : 3;                          /* right 3D screen, left POV */
        }
    }
    if (!menu_dn && a->menu_held) {
        if (a->picker_open) {
            if (a->pick >= 0) { a->pick_mode = a->pick; a->pick_seq++; }
            /* what is still held was for the picker: the game gets it only
             * once let go (a stick left pushed would shove, brake or step
             * the menu) */
            a->stick_wait = a->pick_sticks;
            for (i = 0; i < VRI_COUNT; i++) a->need_neutral[i] = 1;
            closed = 1;
        }
        else a->pulse_start_until = now_ms + c->pulse_ms;
        a->menu_held = 0;
        a->picker_open = 0;
    }
    {
        int tg = tilt_grab_step(a, in, g[0]);   /* -1: the left grip is plain L1 */
        if (g[0] && (tg <= 0)) out->buttons |= PAD_LSHLDR;   /* L1 */
        if (g[2] || tg == 1)   out->buttons |= PAD_RSHLDR;   /* R1 */
        out->lt = (g[1] || tg == 3) ? 255 : 0;               /* L2 */
        out->rt = (g[3] || tg == 2) ? 255 : 0;               /* R2 */
    }

    /* ââ A: the rotation window âââââââââââââââââââââââââââââââââââââ */
    if (a_dn) a->a_held = 1;
    else if (a->a_held) { a->a_held = 0; a->a_release_ms = now_ms; a->a_released_once = 1; }

    /* ââ Y: tap = Triangle, hold = Select âââââââââââââââââââââââââââ */
    if (y_dn && !a->prev[VRI_Y]) { a->y_down_ms = now_ms; a->y_hold_fired = 0; }
    if (y_dn && !a->y_hold_fired && now_ms - a->y_down_ms >= c->reset_hold_ms) {
        a->y_hold_fired = 1;
        a->pulse_back_until = now_ms + c->pulse_ms;
    }
    if (!y_dn && a->prev[VRI_Y] && !a->y_hold_fired)
        a->pulse_y_until = now_ms + c->pulse_ms;
    if (!y_dn) a->y_hold_fired = 0;

    /* ââ right stick click: one Start press (comfort pause), on release,
     * so that it can begin the view-mode combo instead âââââââââââââââââ */
    if (rc_dn && !a->prev[VRI_RCLICK] && !a->both_held) a->rc_pending = 1;
    if (!rc_dn && a->prev[VRI_RCLICK] && a->rc_pending && !a->both_held) a->pulse_start_until = now_ms + c->pulse_ms;
    if (!rc_dn) a->rc_pending = 0;

    if (time_before(now_ms, a->pulse_y_until))     out->buttons |= PAD_Y;
    if (time_before(now_ms, a->pulse_back_until))  out->buttons |= PAD_BACK;
    if (time_before(now_ms, a->pulse_start_until)) out->buttons |= PAD_START;

    a->prev[VRI_Y] = y_dn;
    a->prev[VRI_RCLICK] = rc_dn;

    /* ââ sticks âââââââââââââââââââââââââââââââââââââââââââââââââââââ */
    lx = in->active[0] ? in->lx : 0.0f;
    ly = in->active[0] ? in->ly : 0.0f;
    rx = in->active[1] ? in->rx : 0.0f;
    ry = in->active[1] ? in->ry : 0.0f;
    if (a->stick_wait) {                    /* the picker's stick, until it is back near the centre */
        if (lx * lx + ly * ly < 0.09f) a->stick_wait &= ~1;
        if (rx * rx + ry * ry < 0.09f) a->stick_wait &= ~2;
        if (a->stick_wait & 1) lx = ly = 0.0f;
        if (a->stick_wait & 2) rx = ry = 0.0f;
    }
    deadzone(c->deadzone, &lx, &ly);
    deadzone(c->deadzone, &rx, &ry);
    slx = lx;
    sly = ly;

    switch (c->rotate_mode) {
    case OT_VR_ROTATE_ALWAYS: rotating = 1; break;
    case OT_VR_ROTATE_OFF:    rotating = 0; break;
    default:
        rotating = a->a_held || g[0] || g[1] || g[2] || g[3] ||
                   (a->a_released_once && now_ms - a->a_release_ms < c->air_window_ms);
        break;
    }
    /* The game spins and flips with the left stick: inside the window a
     * deliberate right-stick push takes the left stick's place. */
    takeover = rotating && sqrtf(rx * rx + ry * ry) >= c->rotate_threshold;
    if (takeover) { lx = rx; ly = ry; }
    /* In the air the game turns full spins and flips from the D-pad; the
     * stick alone only tilts the rider part way and back (as on a real pad's
     * stick). Touch has no D-pad, so a firm push (past 0.55) in the air
     * presses it in 8 directions, as the phone's touch stick does. The air
     * latch below still drops up/down after a bump. With the axis snap on
     * (F1) the directions are split where it splits them, 30 degrees from an
     * axis: with even eighths a push 22 to 30 degrees off straight was a pure
     * flip on the stick and a flip with a late spin on the D-pad, a cork. */
    if (c->stick_dpad && (in->rider == OT_VR_RIDER_AIR || in->rider == OT_VR_RIDER_LIFTOFF ||
                          in->rider == OT_VR_RIDER_TAKEOFF) &&
        lx * lx + ly * ly > 0.55f * 0.55f) {
        float deg = atan2f(ly, lx) * RAD2DEG;            /* 0 right, 90 up */
        int s = (int)floorf((deg + 22.5f + 360.0f) / 45.0f) % 8;
        static const uint16_t k8[8] = { PAD_DRIGHT, PAD_DRIGHT | PAD_DUP, PAD_DUP, PAD_DUP | PAD_DLEFT,
                                        PAD_DLEFT, PAD_DLEFT | PAD_DDOWN, PAD_DDOWN, PAD_DDOWN | PAD_DRIGHT };
        if (c->flip_snap) {
            const float t30 = 0.57735027f;               /* tan 30, as flip_snap() */
            const float ax = fabsf(lx), ay = fabsf(ly);
            if (ay > ax * t30) out->buttons |= ly > 0.0f ? PAD_DUP : PAD_DDOWN;
            if (ax > ay * t30) out->buttons |= lx > 0.0f ? PAD_DRIGHT : PAD_DLEFT;
        } else {
            out->buttons |= k8[s];
        }
    }
    {   /* flip assists (docs/re/notes/vr-flips.md, section 3) */
        const int air = in->rider == OT_VR_RIDER_AIR || in->rider == OT_VR_RIDER_LIFTOFF ||
                        in->rider == OT_VR_RIDER_TAKEOFF;
        const int crouch = in->rider == OT_VR_RIDER_CROUCH ||
                           (a->a_held && in->rider == OT_VR_RIDER_GROUND);
        /* F1 axis snap: the game reads rotation in the air as digital (0.5)
         * and the crouch spring chases the stick, so a push past
         * flip_snap_min near an axis becomes that axis at full: thumb arcs
         * no longer cork, and a crouch push winds fully. While crouched
         * without the right stick, X stays analog (it also steers). */
        if (c->wind_guard && c->flip_snap && crouch && !air)
            x_plain = wind_guard(&lx, &ly, c->flip_snap_min, !takeover);
        else if (c->flip_snap && (air || crouch))
            flip_snap(&lx, &ly, c->flip_snap_min, crouch && !air && !takeover);
        /* F2 commit hold (off by default, needs run check R1): in the air, a
         * flick of Flip is kept OT_VR_FLIP_HOLD_MS so it passes the game's
         * 40-degree commit point; the game finishes the turn. A flick the
         * other way cancels it and goes through. */
        if (c->flip_hold_ms && air) {
            int d = ly >= 0.5f ? 1 : ly <= -0.5f ? -1 : 0;
            if (d && d != a->hold_dir) {
                if (a->hold_dir && time_before(now_ms, a->hold_until)) a->hold_dir = 0;   /* cancelled */
                else { a->hold_dir = d; a->hold_until = now_ms + c->flip_hold_ms; }
            }
            if (!d && a->hold_dir && time_before(now_ms, a->hold_until)) ly = (float)a->hold_dir;
            if (!d && !time_before(now_ms, a->hold_until)) a->hold_dir = 0;
        } else {
            a->hold_dir = 0;
        }
        /* F3: a buzz on the right hand when the wind-up is full */
        if (c->flip_buzz && crouch) {
            float w = fmaxf(fabsf(in->wind_spin), fabsf(in->wind_flip));
            if (w >= 0.9f && !a->wind_buzzed) { a->wind_buzzed = 1; a->tick_seq++; a->tick_hand = 1; }
            else if (w < 0.7f) a->wind_buzzed = 0;
        } else {
            a->wind_buzzed = 0;
        }
        /* F5: crouch Y lifted past the game's dead zone, A held on the
         * ground only; riding and the air keep Y plain (the bump fix) */
        if (c->crouch_lift_y && !(c->wind_guard && c->flip_snap) && a->a_held && crouch && !air)
            ly = past_game_deadzone(ly, c->axis_deadzone, c->game_deadzone);
    }
    /* Only X is lifted past the game's dead zone (steering): Y keeps the
     * plain value, so the game's own 0.3805 still ignores a light forward
     * lean, as on a real pad. Lifting Y too flipped riders a bump threw up
     * while the stick rested a little forward. */
    if (!x_plain) lx = past_game_deadzone(lx, c->axis_deadzone, c->game_deadzone);

    motion_step(a, in, now_ms);
    /* motion steering: on the ground only; the stick wins when it is pushed */
    if (a->steer_live && !takeover) {
        if (slx == 0.0f) lx = lift(a->steer_s, c->game_deadzone);
        else if (c->motion_blend < 1.0f)
            lx = clampf(c->motion_blend * lift(a->steer_s, c->game_deadzone) + (1.0f - c->motion_blend) * lx, -1.0f, 1.0f);
    }
    /* tilt brake: stick down while the stick's own Y rests */
    if (a->brake_s > 0.0f && fabsf(sly) < 0.05f && !takeover) ly = -a->brake_s;
    /* motion twist: in the charge and the air; the right stick and a pushed
     * left stick win */
    if (!takeover) {
        if (a->spin_on[0] && slx == 0.0f) lx = lift(a->spin_x, c->game_deadzone);
        if (a->spin_on[1] && fabsf(sly) < 0.05f) ly = lift(a->spin_y, c->game_deadzone);
    }

    /* the air latch (on; OT_VR_AIR_LATCH=0 turns it off), the same rule as
     * the touch stick (ot_touch.c): thrown up by a bump, not a jump, with the
     * stick resting forward: no flip until it has come back near the centre
     * once, or OT_VR_AIR_LATCH_MS (500 = 30 ticks) has passed, so a real drop
     * can still flip; once per air. Armed by the game's own marker, an air
     * begun in event 13 (LIFTOFF: a bump, also from a landing), or the air
     * (16) seen straight after riding or landing (3 / 11 / 12) if a frame
     * missed the one-tick 13; never after a take-off (10, a jump) or a rail
     * (15) (docs/re/notes/liftoff-crash.md). While latched: ly 0 and no D-pad
     * up/down (Flip also reads the pad's Y); spins (X) and the D-pad
     * left/right stay live. */
    if (c->air_latch) {
        const int air = in->rider == OT_VR_RIDER_AIR || in->rider == OT_VR_RIDER_LIFTOFF;
        if (!air) a->latched = a->latch_done = 0;
        else if (!a->latched && !a->latch_done &&
                 (in->rider == OT_VR_RIDER_LIFTOFF ||
                  a->prev_rider == OT_VR_RIDER_GROUND || a->prev_rider == OT_VR_RIDER_LANDING)) {
            a->latched = 1;
            a->latch_ms = now_ms;
        }
        if (a->latched && (fabsf(sly) < 0.3f || now_ms - a->latch_ms >= c->air_latch_ms)) {
            a->latched = 0;
            a->latch_done = 1;                  /* once per air */
        }
        if (a->latched && !takeover && !a->spin_on[1]) {
            ly = 0.0f;
            out->buttons &= (uint16_t)~(PAD_DUP | PAD_DDOWN);
        }
    }
    a->prev_rider = in->rider;

    out->lx = to_axis(lx);
    out->ly = to_axis(ly);
    out->rx = to_axis(rx);
    out->ry = to_axis(ry);
    if (a->picker_open || closed) {         /* the picker has the sticks and buttons */
        memset(out, 0, sizeof *out);
        a->pulse_start_until = 0;
    }
    for (i = 0; i < 4; i++) (void)gv[i];
}
