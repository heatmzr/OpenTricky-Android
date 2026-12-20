/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_dome_warp.h -- Quest: the game's flat image re-mapped for the curved
 * screen (XrCompositionLayerCylinderKHR), so things keep their proportions
 * across the whole arc, not only at its centre.
 *
 * The runtime lays the cylinder's swapchain image linearly over the arc. A
 * flat (rectilinear) render of horizontal angle H laid that way is right at
 * the centre only, and stretches sideways towards the edges by
 * 1 + (2u tan(H/2))^2 (x3.5 at the edges of a 180-degree dome for H = 115).
 * This pass draws the game image into the cylinder image so that the game's
 * angle is spread evenly over the arc instead:
 *
 *   output column s in [0,1] (left to right), row t in [0,1]:
 *     theta = (s - 0.5) * H                      the game's own direction
 *     x     = tan(theta) / tan(H/2)              flat image, -1..1
 *     y     = (2t - 1) / cos(theta)              vertical lines stay straight
 *     sample (u, v) = (0.5 + 0.5 x, 0.5 + 0.5 y); outside 0..1: black.
 *
 * Orientation is kept as it comes (the map is symmetric in x and y), so a
 * bottom-up GL texture stays bottom-up.
 *
 * Height: with the cylinder sized "height = arc length / image aspect" (as
 * ot_xr.c does), the warped image needs the height times
 * ot_dome_warp_height_scale(H, A) = 2 tan(H/2) / H for true proportions:
 * 1.565 at H = 115 degrees (the menus with MenuZoomOut 1.5), 1 as H -> 0. It
 * does not depend on the arc A: the game's angle is spread uniformly, so a
 * wider arc stretches width and height alike once the height is scaled.
 *
 * H is the game's horizontal angle (115 degrees in the menus with
 * MenuZoomOut 1.5; the race's own Hor+ angle in a race), clamped to
 * 1..170 degrees. A defaults to 180 degrees (OT_DOME_WARP_DEFAULT_ARC).
 * OT_XR_DOME_WARP=0 in the environment turns the pass off
 * (ot_dome_warp_enabled).
 */
#ifndef OT_DOME_WARP_H
#define OT_DOME_WARP_H

#ifdef __cplusplus
extern "C" {
#endif

#define OT_DOME_WARP_DEFAULT_ARC 3.14159265358979f    /* A: 180 degrees */

/* 0 when OT_XR_DOME_WARP=0 (read once), else 1. */
int ot_dome_warp_enabled(void);

/* The dome height factor (see above). H, A in radians; A is checked only. */
float ot_dome_warp_height_scale(float H_rad, float A_rad);

/* The mapping itself, on the CPU (tests, and hit-testing a ray on the dome
 * back into the game image): output (s, t) in 0..1 -> source (u, v) in
 * 0..1. Returns 0 when the source point falls outside the image. */
int ot_dome_warp_map(float s, float t, float H_rad, float *u, float *v);

/* The inverse, source (u, v) -> output (s, t): where a point of the game
 * image lands on the dome. Returns 0 outside. */
int ot_dome_warp_unmap(float u, float v, float H_rad, float *s, float *t);

#ifndef OT_DOME_WARP_NO_GL
/* GLES 3. init: compiles the program (call with the context current; again
 * after a context loss). Returns 1 on success. */
int ot_dome_warp_init(void);
void ot_dome_warp_shutdown(void);

/* 1: the target is an sRGB image (the game's values are sRGB-encoded already):
 * decode them first, so the write's encode gives them back. Default 0. */
void ot_dome_warp_set_srgb(int on);

/* Draws src_tex (GL_TEXTURE_2D, src_w x src_h, linear filtering set here)
 * warped into the currently bound framebuffer, viewport 0,0,dst_w,dst_h.
 * Leaves blending, depth test, scissor and culling off, texture unit 0
 * active with src_tex bound; restores no other state. src_w, src_h are kept
 * for the API (the map works in 0..1). */
void ot_dome_warp_draw(unsigned int src_tex, int src_w, int src_h,
                       float H_rad, float A_rad, int dst_w, int dst_h);
#endif

#ifdef __cplusplus
}
#endif

#endif
