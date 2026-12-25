/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * xmashats -- a Santa hat on every rider, in the menus and on the course.
 *
 * XBOX_XMAS_HATS=auto (default): in December, by the device's own date;
 * 1 / on: always; 0 / off: never. XBOX_XMAS_HATS_MONTH=<1-12>: the month
 * "auto" sees, XBOX_XMAS_HATS_CLOCK=<seconds since 1970>: its clock (tests). A
 * clock that was never set counts as no date: no hats.
 *
 * The title draws each rider model through its renderer's 0x0FDF30 (one
 * matrix per skin-weight combination), just before the model's meshes. There
 * the bones' matrices are ready. The hat is our own shape, made here: it is
 * sized from the vertices of the rider's own head and hair, moved by the head
 * bone and queued as coloured triangles (the shape and its colours are written
 * out in xmashats.c by hand; no model or picture was used). Hair much taller than a head
 * gets a small hat on top of it. The tip swings in real time. On a course the
 * title draws riders nearer in depth than they are; the hats' strips follow
 * (0x1009D0). Drawing only: nothing of the title's data is
 * changed, and the simulation never sees it.
 */
#ifndef XMASHATS_H
#define XMASHATS_H
void (*xmashats_lookup(unsigned int xbox_va))(void);
/* XBOX_XMAS_HATS was changed while the game runs (extras.c, on the game's
 * thread): read it again, from the next rider drawn on. */
void xmashats_reread(void);
#endif
