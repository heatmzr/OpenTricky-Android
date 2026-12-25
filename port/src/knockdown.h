/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * knockdown -- Knockdown races (XBOX_KNOCKDOWN=1, off by default).
 *
 * The game keeps a whole knockdown mode (game mode 0 at 0x1DEC94): places by
 * knockdowns dealt minus falls, every rider chasing the one ahead, harder
 * hits, falls counted, every AI a rival. Its menus, HUD, loading art and
 * results page were cut, so a race run in mode 0 ends on a results screen
 * that never appears. Here a Single Event race (mode 2) stays mode 2 for all
 * its screens, and only the knockdown rule functions run in mode 0. The results
 * screen keeps the race's own order: the game has no results order for
 * knockdowns. Off: every hook calls straight through.
 */
#ifndef KNOCKDOWN_H
#define KNOCKDOWN_H

extern int g_knockdown_on;

void knockdown_init(void);                      /* reads XBOX_KNOCKDOWN */
void (*knockdown_lookup(unsigned int xbox_va))(void);
unsigned long long knockdown_calls(void);       /* rule calls run as knockdown */
void knockdown_hud_body(void);                  /* hud_anchor: the race HUD body, plus the KO count */

#endif
