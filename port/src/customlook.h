/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * customlook.h -- a "Custom Look" item in the game's Options; see customlook.c. */
#ifndef CUSTOMLOOK_H
#define CUSTOMLOOK_H
/* The hook for xbox_va, or 0. next = the hook another module would hand out
 * for the same address (or 0): ours call it for every object that isn't ours.
 * Off (XBOX_CUSTOM_LOOK unset) it hands out nothing. */
void (*customlook_lookup(unsigned int xbox_va, void (*next)(void)))(void);
#endif
