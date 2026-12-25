/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * patchslots -- courses past 10,000 terrain patches (XBOX_PATCH_SLOTS=1,
 * off by default). See patchslots.c and port/tools/fork/fix_patchslots.py.
 */
#ifndef FORK_PATCHSLOTS_H
#define FORK_PATCHSLOTS_H
#include <stdint.h>

extern int g_fix_patchslots;
void     patchslots_init(void);
uint32_t ot_patch_slot_get(uint32_t i);
void     ot_patch_slot_set(uint32_t i, uint32_t slot);
void     ot_patch_slots_clear(void);
/* the load hook that turns it on for a course past 10,000 patches */
void   (*patchslots_lookup(unsigned int xbox_va))(void);

#endif
