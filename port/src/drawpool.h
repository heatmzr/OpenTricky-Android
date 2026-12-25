/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/* drawpool -- twice the draw items per frame (XBOX_DRAW_POOL=1). See drawpool.c. */
#ifndef DRAWPOOL_H
#define DRAWPOOL_H
#include <stdint.h>
int ot_drawpool_on(void);
uint32_t ot_drawpool_index(uint32_t set, uint32_t slot);
uint32_t ot_drawpool_off(uint32_t set, uint32_t slot);
uint32_t ot_drawpool_rec_bytes(void);
unsigned ot_drawpool_items(void);
uint32_t ot_vblock_base(uint32_t first, uint32_t k);
void ot_vblock_snap(uint32_t file);
int ot_vblock_match(uint32_t file, uint32_t i, uint32_t k, uint32_t live);
#endif
