/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * customlook.h -- the player's own rider looks, picked in Options > Extras; see customlook.c. */
#ifndef CUSTOMLOOK_H
#define CUSTOMLOOK_H
/* Looks found in the looks folder (0: none, or switched off), and the active
 * one's name ("Original": none). The first call reads the folder and puts the
 * remembered look on. */
int customlook_count(void);
const char *customlook_active(void);
/* A new list page of the looks, for a CreateNext to return (0: no looks). */
unsigned int customlook_page(void);
/* The hook for xbox_va, or 0. next = the hook another module would hand out
 * for the same address (or 0): ours call it for every object that isn't ours.
 * With no looks it hands out nothing. */
void (*customlook_lookup(unsigned int xbox_va, void (*next)(void)))(void);
#endif
