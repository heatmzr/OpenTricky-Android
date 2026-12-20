/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * TV-only game-logic savings (docs/re/proposals/tv-thin/README.md).
 *
 *   OT_TV_CRT  = 0 off (default) | 1 native sin/cos/floor | 2 check: run the original
 *                AND the native code, log any difference, keep the original result
 *                | 3 like 1 plus atan2/asin (only after mode 2 shows no differences)
 *   OT_TV_THIN = 0 off (default) | 1 on: AI rider pose every OT_TV_POSE_N ticks (2),
 *                AI rider lighting every OT_TV_LIGHT_N ticks (4)
 */
#ifndef FORK_TVTHIN_H
#define FORK_TVTHIN_H

void tvthin_init(void);
void (*tvthin_lookup(unsigned int xbox_va))(void);

#endif
