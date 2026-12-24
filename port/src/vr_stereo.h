/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * vr_stereo.h -- Meta Quest: the game drawn once per eye.
 *
 * Every tick of the game is drawn twice, left eye then right eye (the second
 * one is fps_cap's extra render without a tick, the way its DUP test does),
 * and each picture is tagged for the headset (ot_xr_tag):
 *   in the scene (OT_XR_MODE chase / pov, races): the view the game built
 *     for the tick is moved to the eye -- the game's camera, its horizon
 *     levelled, then the eye's pose from the headset in it, at life size --
 *     and the projection is the eye's own field of view. The headset gets
 *     each eye's pose with its picture (a projection layer): the world stays
 *     put when you turn your head between two game frames.
 *   on the 3D screen (screen3d, and the menus of chase / pov): the game's
 *     camera stays; each eye's projection is shifted sideways (an off-axis
 *     pair converged at OT_XR_CONVERGE metres), so 3D scenes get depth on the
 *     screen and the flat parts (text, HUD) stay on it.
 *
 * Everything here runs on the game's render thread, inside the renders.
 * Without OpenXR (every other platform) these are empty.
 */
#ifndef VR_STEREO_H
#define VR_STEREO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A mode that draws two eyes is on (XR running, not "screen"). */
int  vrs_stereo(void);
/* 1 while a race is loaded (app -> level -> race), 0 in the front-end menus. */
int  vrs_in_race(void);
/* The player rider: 0 unknown / no race, 1 ground, 2 crouch, 3 air, 4 rail,
 * 5 crash, 6 other (reset, gate, landing, take-off), 7 lift-off without a
 * jump (event 13, a bump), 8 take-off (10, a jump), 9 landing (11, 12):
 * ot_vr_input.h OT_VR_RIDER_*. */
int  vrs_rider_state(void);
/* The player rider's pre-wind springs while crouched, -1..1 (1 = full wind):
 * spin R+0x24C, flip R+0x258 (docs/re/notes/vr-flips.md). 0 = no rider. */
int  vrs_rider_wind(float *spin, float *flip);

/* Around one render of the game: race = InGameState (st its this), else a
 * menu. eye 0 / 1. The views moved for the eye are put back at the end. */
void vrs_render_begin(int race, uint32_t st, int eye);
void vrs_render_end(void);

/* After the title built a perspective projection (Matrix_BuildPerspectiveProjection,
 * out = the matrix, aspect its argument): made the eye's. */
void vrs_projection(uint32_t out, float aspect);
/* SkyNode_Draw 0x0DE390 (vt+8, OT_XR builds only): the sky dome at infinity on the 3D screen */
void vrs_hook_sky(void);

#ifdef __cplusplus
}
#endif
#endif /* VR_STEREO_H */
