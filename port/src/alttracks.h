/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/* alttracks.h -- alternate tracks: a track pack in place of a course (AltTracks=<pack>); see alttracks.c. */
#ifndef ALTTRACKS_H
#define ALTTRACKS_H
/* Reads XBOX_ALTTRACKS / XBOX_ALTTRACKS_DIR; off (unset) hooks nothing. */
void alttracks_init(void);
/* recomp_lookup_manual(): the lift-to-lift race tick hook (0x0AD4A0), only with
 * XBOX_ALTTRACKS_LIFTRIDE=1; `next` = the hook it replaced in the chain (0: the
 * translated body). Off: 0 for every address. */
void (*alttracks_lookup(unsigned int xbox_va, void (*next)(void)))(void);
#endif
