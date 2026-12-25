/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_xr.h -- Meta Quest: the OpenXR session, the picture's place in the
 * headset and the Touch controllers as the game's pad.
 *
 * Stage 1 of docs/quest/DESIGN-STATUS.md. The game draws as on every other
 * platform; at present, instead of a window, its picture goes to a frame
 * slot that the XR thread shows on a world-locked screen in front of the
 * player (an OpenXR quad layer, re-projected by the compositor at the
 * headset's own rate, so head motion stays smooth while the game runs at
 * 60). The XR thread also reads the controllers and turns them into an
 * Xbox pad for player 1 (ot_xr_input.c).
 *
 * Every function is safe to call when the session never started (a phone,
 * a missing runtime): they then report "no XR" and the caller carries on.
 */
#ifndef OT_XR_H
#define OT_XR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start the XR thread. Called once on the game's GL thread with its EGL
 * context current (the XR thread's context shares its textures). Returns 1
 * when the XR thread is running. */
int  ot_xr_start(void);
int  ot_xr_active(void);

/* Present: draw the frame into the returned framebuffer (w x h, bottom-up,
 * as GL), then call ot_xr_end_present. begin returns 0 when there is no XR
 * session: present to the window instead. Game GL thread only. */
int  ot_xr_begin_present(unsigned want_w, unsigned want_h, unsigned *fbo, unsigned *w, unsigned *h);
void ot_xr_end_present(double aspect);

/* The controllers as an Xbox pad (XINPUT_GAMEPAD layout: buttons, triggers,
 * sticks). Returns 0 when no controller is active (then *pad is zeroed). */
typedef struct OtXrPad {
    uint16_t buttons;
    uint8_t  lt, rt;
    int16_t  lx, ly, rx, ry;
    uint8_t  pause;             /* Start is the pause on focus loss: nobody pressed it */
} OtXrPad;
int  ot_xr_get_pad(OtXrPad *pad);

/* The menu pointer (OT_VR_POINT=1; ot_vr_point.h), at each of the game's pad
 * reads, after ot_pad_source_step: pad_in_charge = a Bluetooth pad has player
 * 1; *pad = the Touch controllers' state, changed for the game (a pointing
 * trigger taken out, the menu presses put in). Nothing when unset. */
void ot_xr_point_pad(int pad_in_charge, OtXrPad *pad);

/* Rumble from the game (XInputSetState): 0..65535 per motor. */
void ot_xr_rumble(uint16_t left, uint16_t right);

/* ── View modes (OT_XR_MODE; both sticks clicked and held 1 s cycles) ──
 *   screen    the game on a flat screen in front of you (stage 1)
 *   screen3d  the same screen, in 3D: each eye drawn from its own place
 *   chase     in the scene, behind the rider (the game's chase camera, your
 *             head free to look around, the horizon kept level)
 *   pov       in the scene, at the rider's head, facing where the chase
 *             camera faces, horizon level
 * Menus are on the 3D screen in every mode but screen. */
enum { OT_XR_MODE_SCREEN, OT_XR_MODE_SCREEN3D, OT_XR_MODE_CHASE, OT_XR_MODE_POV, OT_XR_MODE_COUNT };
int  ot_xr_mode(void);
void ot_xr_set_mode(int mode);           /* any thread */
const char *ot_xr_mode_name(int mode);

/* One eye as the headset predicts it: pose in the XR "local" space (metres,
 * x right, y up, -z forward; the origin is where you last recentred) and
 * its field of view (angles in radians, left and down negative). */
typedef struct OtXrEyeView {
    float pos[3];
    float rot[4];                        /* quaternion x, y, z, w */
    float fov[4];                        /* left, right, up, down */
} OtXrEyeView;

/* The newest eye views (2), 0 when none yet. Any thread. */
int  ot_xr_views(OtXrEyeView v[2]);
unsigned ot_xr_recenter_count(void);      /* goes up when the headset recentres */
void ot_xr_set_vignette(float k);         /* 0 none .. 1 full; scene pairs only */

/* What the next present is: eye -1 = a plain picture, 0 = left, 1 = right
 * of the pair `pair`; world = drawn from v[eye] in the scene (a projection
 * layer: the headset places it with v), else the 3D screen. Consumed by the
 * next ot_xr_end_present. Game GL thread. */
void ot_xr_tag(int eye, int world, unsigned pair, const OtXrEyeView v[2]);

/* The tag of the picture being drawn now (the pump thread, between the tag
 * and its present): 1 and its eye, world flag and eye view, else 0. */
int  ot_xr_current_tag(int *eye, int *world, OtXrEyeView *v);

#ifdef __cplusplus
}
#endif
#endif /* OT_XR_H */
