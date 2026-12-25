/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_aim.h -- Quest: where a controller's aim meets the menu screen, and
 * what that is in the menus' own 640 x 480 space.
 *
 * All in the space the screen is placed in: metres, x right, y up, -z ahead.
 * Pure maths, no OpenXR and no GL: port/quest/tests/vr_aim_test.c.
 */
#ifndef OT_VR_AIM_H
#define OT_VR_AIM_H

/* The screen as ot_xr.c hands it to the headset: a flat one facing +z, or
 * the inside of a cylinder round (pos), its middle towards -z. */
typedef struct OtAimScreen {
    int   curved;
    float pos[3];           /* flat: the middle; curved: the cylinder's own middle */
    float w, h;             /* metres (curved: h only) */
    float radius, angle;    /* curved: metres, radians */
    float u0, u1;           /* the part of the picture shown across it (0..1) */
    float warp_h;           /* ot_dome_warp's horizontal angle, 0 = a plain copy */
} OtAimScreen;

/* The ray (org, unit dir) on the screen: 1 with the place p in metres, and
 * u, v across and down the game's picture (0..1); 0 when it misses. */
int  ot_vr_aim_hit(const OtAimScreen *s, const float org[3], const float dir[3],
                   float p[3], float *u, float *v);

/* A place on the picture in the menus' 640 x 480 space. frame = the menus'
 * frame as a part of the picture's width (4:3 menus on a 16:9 picture: 0.75),
 * size = their 2D's size in it (MenuSize; 1 = whole). Beside the frame, where
 * wide menus show the carousels' neighbours: the frame's own edge at that
 * height (0 or 640), so a pull there steps that way. 0 above or below it. */
int  ot_vr_aim_menu(float u, float v, float frame, float size, float *mx, float *my);

/* The unit direction -z of a pose with orientation q (x, y, z, w). */
void ot_vr_aim_dir(const float q[4], float dir[3]);

/* A light smoothing: s follows dir, slowly for a tremble and at once for a
 * real move. *have = 0 starts afresh. */
void ot_vr_aim_smooth(float s[3], int *have, const float dir[3]);

/* A flat strip or disc for the beam and the dot: at p, its +y along up (the
 * beam's direction, or near enough), its face turned to eye. q = x, y, z, w. */
void ot_vr_aim_face(const float p[3], const float up[3], const float eye[3], float q[4]);

#endif
