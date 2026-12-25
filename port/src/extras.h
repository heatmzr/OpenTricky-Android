/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * extras.h -- "Extras", a 6th item in the game's Options; see extras.c. */
#ifndef EXTRAS_H
#define EXTRAS_H
/* The hook for xbox_va, or 0. next = the hook another module would hand out
 * for the same address (or 0): ours call it for every object that isn't ours. */
void (*extras_lookup(unsigned int xbox_va, void (*next)(void)))(void);
/* customlook.c, after a pick in its list: the row shows the new look.
 * remember: also have the looks on from the next start (CustomLook). kept: 0 =
 * the pick itself could not be written. */
void extras_look_picked(int remember, int kept);
#endif
