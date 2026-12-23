/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * distfog -- distance fog that follows the draw radius (XBOX_DIST_FOG, off
 * by default).
 *
 * The title's fog is exponential, computed in the vertex shader from c3.w =
 * the density gfx+0x15928 (1e-5 in clear weather), uploaded by 0xFCF90 from
 * the terrain draw 0xF8F10 and the mesh draw 0x104330, both inside
 * SceneRenderer_RenderFrame 0x105CE0. At 1e-5, 74 % of a colour is left at
 * the 30000-unit edge of the drawn cells, so the edge (trees popping at the
 * square cell window, the far plane) shows as a hard line; it shows more on
 * wide open custom tracks and with DrawDistance Far / Max.
 *
 * Around RenderFrame only, while a level is loaded, the density is raised so that
 * XBOX_DIST_FOG_EDGE of a colour (default 0.35) is left at the draw radius
 * in use while a level is loaded (track record +0x60, +0x64 split screen: as drawdist.c applies it
 * for Original / Far / Max). It is never lowered. The heavy-weather tests
 * (density > [0x19CFA4] = 2e-5: no sky dome, clear to the fog colour, no
 * lens flare; read in 0xDF410, 0xE08C0, 0xE13F0, 0x101D00, 0x104060,
 * 0x105CE0, 0x106300) keep their answers: the threshold is moved by the same
 * amount for the call. With weather (density over the threshold) nothing
 * changes. Both are put back after the call (the threshold also scales the
 * weather density in the per-track setup 0xFD3E0, which never runs inside a
 * frame), keeping the step the title's own easing (0xFDDF0) made meanwhile.
 *
 *   XBOX_DIST_FOG=0 (default) | 1 / auto (follow the radius) | <density>
 *                  (fixed, e.g. 3e-5)
 *   XBOX_DIST_FOG_EDGE=0.05..0.95   colour left at the radius (auto)
 *
 * Hooked: 0x105CE0 (the frame) and 0xF8F10 (the terrain draw, which
 * uploads the constants that the meshes drawn after it use too; measured:
 * the frame hook alone never ran on the Windows build). drawdist.c's own
 * 0xF8F10 hook, when it hands one out, runs inside this one. With
 * XBOX_PASS_TAGS, pass_tags.c's hook on 0x105CE0 is consulted first.
 */
#ifndef FORK_DISTFOG_H
#define FORK_DISTFOG_H

void distfog_init(void);
void (*distfog_lookup(unsigned int xbox_va))(void);

#endif
