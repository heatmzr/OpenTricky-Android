/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_vr_input.h -- Touch / Touch Plus controllers -> the game's Xbox pad.
 *
 * Pure logic, no OpenXR: ot_xr.c samples the actions into an OtVrRaw each
 * headset frame and ot_vr_adapter_step turns that into the pad player 1
 * reads (XInputGetState, ot_pad.c). Tested on the PC by
 * port/quest/tests/vr_input_test.c.
 *
 * The mapping follows docs/quest/OpenTricky_Quest3_VR_Design_Spec.md Â§2,
 * limited to what the game itself offers (docs/quest/AUDIT.md):
 *
 *   Left stick            left stick (steer, speed/brake, lean)
 *   Right stick           left stick while rotating (charge held, a short
 *                         time after the jump, or a grab held): spins and
 *                         flips; always also sent as the right stick
 *   A                     A (Cross: crouch/charge, release to jump)
 *   B                     X (Square: boost / tweak)
 *   X, left stick click   left stick press (L3: cancel the charge)
 *   Y tap                 Y (Triangle)
 *   Y held 600 ms         Back (Select)
 *   Left grip / trigger   White (L1) / left trigger (L2)
 *   Right grip / trigger  Black (R1) / right trigger (R2)
 *   Left Menu             Start
 *   Right stick click     Start, one press (comfort pause)
 *
 * The game has no rider state the adapter could read yet (AUDIT.md: not
 * located), so state-dependent rows of the spec are approximated without
 * it; what is approximated is listed in docs/quest/DESIGN-STATUS.md.
 *
 * Sticks: X is lifted past the game's 0.3805 dead zone (steering starts at
 * once); Y is not, so a light forward lean stays a nothing, as on a pad.
 *
 * Motion controls (docs/re/notes/vr-motion-controls.md), all off by default,
 * in "SSX Tricky env.txt":
 *   OT_VR_MOTION_STEER=1       left-hand roll steers, riding on the ground
 *                              only (not in the charge, not in the air); the
 *                              stick wins when pushed; a recentre (Meta
 *                              button held) takes the hand's roll then as straight
 *   OT_VR_MOTION_STEER_DEG=35  roll for full lock
 *   OT_VR_MOTION_STEER_DZ=4    roll ignored round straight
 *   OT_VR_MOTION_SPIN=1        while A is held or in the air: right-hand
 *                              twist (heading) spins, tip forward / back
 *                              front / back flips, against the hand's pose
 *                              when A was pressed (or the ground left); the
 *                              right stick still takes over
 *   OT_VR_MOTION_SPIN_DZ=20    degrees before a twist counts
 *   OT_VR_MOTION_SPIN_FULL=45  degrees past that for a full push
 *   OT_VR_MOTION_SMOOTH_MS=70  smoothing of both
 *   OT_VR_AIR_LATCH=1          thrown up by a bump (not a jump) with the
 *                              stick resting forward: no flip until the stick
 *                              comes back near the centre once, or
 *                              OT_VR_AIR_LATCH_MS (500 = 30 ticks) has passed
 *                              (on by default; 0 = off)
 * Flip assists (docs/re/notes/vr-flips.md, section 3):
 *   OT_VR_FLIP_SNAP=1          in the air and the crouch, a push of
 *                              OT_VR_FLIP_SNAP_MIN (0.5) or more within 30
 *                              degrees of an axis is that axis at full, the
 *                              diagonals both (a cork); crouched without the
 *                              right stick, X stays analog (on; 0 = off)
 *   OT_VR_FLIP_HOLD=1          in the air a flip flick is held
 *                              OT_VR_FLIP_HOLD_MS (180) so the game finishes
 *                              the turn (off by default: needs run check R1)
 *   OT_VR_FLIP_BUZZ=1          a buzz on the right hand when the crouch
 *                              wind-up reaches 0.9 (on)
 *   OT_VR_CROUCH_LIFT_Y=1      crouched with A held on the ground: Y lifted
 *                              past the game's dead zone like X (on)
 * SSX Blur-style scheme:
 *   OT_VR_SCHEME=blur          turns on OT_VR_MOTION_STEER, OT_VR_MOTION_SPIN
 *                              and OT_VR_TILT_GRAB together (each variable
 *                              still overrides); off by default
 *   OT_VR_TILT_GRAB=1          Blur's "Z + tilt picks one of 4 grabs": in the
 *                              air, the left grip held, the left hand's tilt
 *                              against its pose when the grip was taken picks
 *                              the grab: tip forward R1, back R2, roll right
 *                              L2, level or roll left L1 (the grip's own);
 *                              a buzz on each pick. Other grab buttons still
 *                              add to it (combos, Übers = grabs + B as now).
 *                              On the ground the grip is plain L1.
 *   OT_VR_TILT_GRAB_DEG=25     tilt that counts
 *   OT_VR_TILT_BRAKE=1         riding: the left hand tipped back past
 *                              OT_VR_TILT_BRAKE_DEG (30) brakes (stick down,
 *                              full 20 degrees later); level = a recentre
 *   OT_VR_MOTION_RAIL=1        with OT_VR_MOTION_SPIN (on): on a rail,
 *                              right-hand twist = rail spin (X only, no tip)
 *   OT_VR_MOTION_BLEND=1       1: the stick wins when pushed (default);
 *                              0.5: hand roll and stick mixed half and half
 * Blur's drawn-shape Übers are left out on purpose: reviewers found them
 * unreliable (docs/re/notes/ssx3-ontour-ideas.md, vr-motion-controls.md).
 * A short buzz when motion steering first takes over and when a twist is
 * recognised.
 *
 * Safety (spec Â§4, Â§6): after ot_vr_adapter_release (focus loss, tracking
 * loss, a controller gone) every output is released and each input must be
 * seen released before it acts again, so nothing held through a pause fires
 * on resume.
 */
#ifndef OT_VR_INPUT_H
#define OT_VR_INPUT_H

#include <stdint.h>
#include "ot_xr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OtVrRaw {
    int   active[2];                    /* controller 0 = left, 1 = right, tracked and connected */
    float lx, ly, rx, ry;               /* sticks, -1..1, +y = up */
    float lgrip, rgrip, ltrig, rtrig;   /* 0..1 */
    int   a, b, x, y;
    int   lclick, rclick, menu;
    int   in_menu;                      /* front-end menus (no race loaded): B = Back */
    /* motion: the grip pose of each hand, its orientation (x, y, z, w) in the
     * LOCAL space (x right, y up, -z forward), and whether it is tracked */
    float hand_q[2][4];
    int   hand_valid[2];
    int   rider;                        /* OT_VR_RIDER_* (vrs_rider_state) */
    unsigned recenter;                  /* ot_xr_recenter_count: re-zero on a change */
    float wind_spin, wind_flip;         /* the rider's pre-wind springs, -1..1 (vrs_rider_wind; 0 when unknown) */
} OtVrRaw;

enum { OT_VR_RIDER_UNKNOWN = 0, OT_VR_RIDER_GROUND, OT_VR_RIDER_CROUCH, OT_VR_RIDER_AIR,
       OT_VR_RIDER_RAIL, OT_VR_RIDER_CRASH, OT_VR_RIDER_OTHER,
       OT_VR_RIDER_LIFTOFF,            /* in the air, thrown up without a jump (event 13: a bump) */
       OT_VR_RIDER_TAKEOFF,            /* a jump leaving the ground (event 10) */
       OT_VR_RIDER_LANDING };          /* landing (events 11, 12) */

typedef struct OtVrConfig {
    float    deadzone;                  /* radial, remaining travel rescaled (0.15) */
    float    game_deadzone;             /* the game's own per-axis dead zone the left stick starts past (0.3805; 0 = off) */
    float    axis_deadzone;             /* per-axis dead zone before that lift: no flip from a hard turn (0.15) */
    float    grab_on, grab_off;         /* grip / trigger hysteresis (0.60 / 0.40) */
    float    rotate_threshold;          /* right-stick magnitude that takes over the left stick (0.35) */
    int      rotate_mode;               /* OT_VR_ROTATE_* */
    uint32_t air_window_ms;             /* rotation window after A is released (1500) */
    uint32_t reset_hold_ms;             /* Y held this long = Back (600) */
    uint32_t pick_hold_ms;              /* Menu held this long = the view-mode picker (350) */
    uint32_t pulse_ms;                  /* length of a one-shot press (100) */
    /* motion (all off by default, docs/re/notes/vr-motion-controls.md) */
    int      motion_steer;              /* OT_VR_MOTION_STEER=1: left-hand roll steers on the ground */
    float    steer_deg;                 /* roll for full lock (35) */
    float    steer_dz_deg;              /* roll ignored round the zero (4) */
    int      motion_spin;               /* OT_VR_MOTION_SPIN=1: right-hand twist / tip spins and flips */
    float    spin_dz_deg;               /* twist ignored before this (20); lets go below 3/4 of it */
    float    spin_full_deg;             /* twist past the dead zone for a full push (45) */
    float    smooth_ms;                 /* motion smoothing time constant (70) */
    int      air_latch;                 /* OT_VR_AIR_LATCH=1: no flip from a stick held forward when a bump throws you up */
    unsigned air_latch_ms;              /* OT_VR_AIR_LATCH_MS=500: the latch lets go after this (30 ticks) even with the stick held */
    /* flip assists (docs/re/notes/vr-flips.md, section 3) */
    int      flip_snap;                 /* F1 OT_VR_FLIP_SNAP=1 (on): in the air and the crouch, a push near an axis is that axis at full */
    float    flip_snap_min;             /* OT_VR_FLIP_SNAP_MIN=0.5: the push that snaps (the game's own 0.5, so no new flips) */
    unsigned flip_hold_ms;              /* F2 OT_VR_FLIP_HOLD=1 (off by default): a flick held this long (OT_VR_FLIP_HOLD_MS=180) */
    int      stick_dpad;                /* OT_VR_STICK_DPAD=1 (on): in the air a firm stick push also presses the D-pad (Touch has none) */
    int      flip_buzz;                 /* F3 OT_VR_FLIP_BUZZ=1 (on): a buzz when the crouch wind-up reaches 0.9 */
    int      crouch_lift_y;             /* F5 OT_VR_CROUCH_LIFT_Y=1 (on): crouch Y past the game's dead zone, A held on the ground only */
    int      wind_guard;                /* OT_VR_WIND_GUARD=1 (on): crouched, a mostly sideways push winds no flip and a mostly up / down one no spin; no lift of Y (0 = as before) */
    /* SSX Blur-style scheme (OT_VR_SCHEME=blur: motion steer + motion spin +
     * tilt grabs; each also on its own variable). Off by default. */
    int      tilt_grab;                 /* OT_VR_TILT_GRAB=1: in the air, left grip held + left-hand tilt picks the grab */
    float    tilt_grab_deg;             /* OT_VR_TILT_GRAB_DEG=25: tilt that counts (forward R1, back R2, roll right L2, else L1) */
    float    motion_blend;              /* OT_VR_MOTION_BLEND=1: 1 = the stick wins when pushed; below 1 the steer is mixed, b*hand + (1-b)*stick */
    int      tilt_brake;                /* OT_VR_TILT_BRAKE=1: riding, the left hand tipped back brakes (stick down) */
    float    brake_deg;                 /* OT_VR_TILT_BRAKE_DEG=30: tip back that starts the brake; full 20 degrees later */
    int      motion_rail;               /* OT_VR_MOTION_RAIL=1 (with motion spin): on a rail, right-hand twist = rail spin (X only) */
} OtVrConfig;

enum { OT_VR_ROTATE_WINDOW = 0, OT_VR_ROTATE_ALWAYS = 1, OT_VR_ROTATE_OFF = 2 };

/* inputs that wait for a release after ot_vr_adapter_release */
enum { VRI_A, VRI_B, VRI_X, VRI_Y, VRI_LCLICK, VRI_RCLICK, VRI_MENU,
       VRI_LGRIP, VRI_RGRIP, VRI_LTRIG, VRI_RTRIG, VRI_COUNT };

typedef struct OtVrAdapter {
    OtVrConfig cfg;
    int      need_neutral[VRI_COUNT];
    int      grab_on[4];               /* hysteresis state: lgrip, ltrig, rgrip, rtrig */
    int      prev[VRI_COUNT];
    int      a_held;
    uint32_t a_release_ms;
    int      a_released_once;
    uint32_t y_down_ms;
    int      y_hold_fired;
    uint32_t pulse_y_until, pulse_back_until, pulse_start_until;
    /* both sticks clicked together: held 1 s = next view mode (counted in
     * mode_cycles); neither click reaches the game while both are down */
    uint32_t both_down_ms;
    int      both_held, both_fired, rc_pending;
    unsigned mode_cycles;
    /* the view-mode picker: Menu tapped = Start (on release); held
     * OT_VR_PICK_HOLD_MS (350) = the picker open, a stick pushed picks
     * (up flat screen, right 3D screen, down chase, left POV), letting go of
     * Menu applies it (counted in pick_seq, the mode in pick_mode); let go
     * with nothing picked: nothing changes. Nothing reaches the game while open. */
    uint32_t menu_down_ms;
    int      menu_held, picker_open, pick;  /* pick: OT_XR_MODE_*, -1 none yet */
    int      pick_sticks, stick_wait;       /* bit 0 left, 1 right: the sticks that picked; kept from the game until centred */
    unsigned pick_seq;
    int      pick_mode;
    /* motion */
    unsigned recenter_seen;
    int      have_recenter;
    float    steer_zero;                /* roll (degrees) taken as straight, from the last recentre */
    float    brake_zero;                /* left-hand pitch taken as level, from the last recentre */
    float    brake_s;                   /* smoothed brake 0..1 */
    float    steer_s;                   /* smoothed steering, -1..1 */
    int      steer_live;                /* motion steering drives X this frame (on the ground, pose tracked) */
    int      steer_ticked;              /* the one buzz when it first takes over, again after a recentre */
    float    spin_ref[4];               /* right-hand orientation when the rotation began */
    int      spin_have_ref, spin_on[2]; /* hysteresis per axis: yaw, pitch */
    int      spin_on_rail;              /* the reference was taken on a rail (a new one on getting on or off) */
    float    spin_x, spin_y;            /* smoothed twist output */
    uint32_t last_ms;
    unsigned tick_seq;                  /* a short buzz wanted (motion engaged): ot_xr.c */
    int      tick_hand;                 /* 0 left, 1 right */
    /* the air latch */
    int      prev_rider, latched, latch_done;
    uint32_t latch_ms;                  /* when it latched */
    /* flip assists */
    int      hold_dir;                  /* F2: the flip being held, -1 / +1, 0 none */
    uint32_t hold_until;
    int      wind_buzzed;               /* F3: buzzed for this wind-up */
    /* tilt grabs */
    int      tg_have_ref, tg_dir;       /* tg_dir: 0 neutral (L1), 1 forward (R1), 2 back (R2), 3 roll right (L2) */
    float    tg_ref_pitch, tg_ref_roll; /* left-hand pose when the grip was taken */
} OtVrAdapter;

void ot_vr_config_default(OtVrConfig *c);
void ot_vr_config_from_env(OtVrConfig *c);       /* OT_VR_* variables, see DESIGN-STATUS.md */
void ot_vr_adapter_init(OtVrAdapter *a, const OtVrConfig *c);
void ot_vr_adapter_release(OtVrAdapter *a);      /* focus/tracking loss: release all, re-arm on neutral */
void ot_vr_adapter_step(OtVrAdapter *a, const OtVrRaw *in, uint32_t now_ms, OtXrPad *out);
/* motion helpers (exposed for the tests): degrees from a grip orientation */
float ot_vr_hand_roll_deg(const float *q);
void  ot_vr_hand_yaw_pitch_deg(const float *q, float *yaw, float *pitch);

#ifdef __cplusplus
}
#endif
#endif /* OT_VR_INPUT_H */
