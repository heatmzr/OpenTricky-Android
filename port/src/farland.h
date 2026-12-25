/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * farland -- land out to the horizon past the game's draw radius
 * (XBOX_FAR_LAND, off by default).
 *
 * The game draws whole 100 m cells out to at most about 500 m (the visible
 * list holds 162 cells, docs/perf/README.md); past that is sky. This draws a
 * coarse heightmap of the land around a course (a baked .otfl file, see
 * the far-land tool) only where the game drew nothing: one depth just under
 * the far plane, tested against the game's depth and never written, so it
 * can't cover the course, trees or riders in whatever order they are drawn.
 * Tiles and the cells in them go back to front instead. The course's own
 * land is left out of the file (the bake tool's world mask). Every D3D8
 * state it sets is read first and put back; it clears nothing.
 *
 * How: at the first terrain draw of a frame (0xF8F10, through distfog.c's
 * hook), the camera (InGameState view 0: matrix +0xC0, vertical angle
 * +0x100) is copied to a small ring and NOP 0x5B000000 | n is put in the
 * push buffer. The pump reaches it in stream order and calls farland_draw,
 * which draws with the D3D8 device's fixed-function path and fog. One
 * view only (no split screen); in the headset each eye is drawn, not yet
 * tried on one.
 *
 *   XBOX_FAR_LAND=1             each pack's own farland.otfl (off when unset or 0)
 *   XBOX_FAR_LAND=<file.otfl>   that file instead (tests)
 *   XBOX_FAR_LAND_FOG=a,b       linear fog from a to b metres (default from the file)
 *   XBOX_FAR_LAND_LOG=1         a line per 600 frames
 */
#ifndef FORK_FARLAND_H
#define FORK_FARLAND_H

void farland_init(void);
int  farland_on(void);
/* Game thread, at a terrain draw: mark the push stream for this frame's land. */
void farland_mark(void);
/* Game thread, at the start of a frame render (0x105CE0). */
void farland_frame(void);

#endif
