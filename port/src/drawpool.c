/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * drawpool -- twice the draw items per frame (XBOX_DRAW_POOL=1), for dense
 * courses (more trees and signs).
 *
 * The renderer queues each visible mesh part as one draw item (0x1013D0): a
 * 0x60 record in one of two frame buffers ([r+0x18E5E0/E4], 1,700 each,
 * allocated 0x4FB00 at 0x104C00) and a 0xE0 constant block (a D3D vertex
 * buffer the GPU reads) from an array of 4 sets x 1,700 inside the renderer at
 * r+0x1A790. Grid records (0x1017E0) take blocks from the same array. No path
 * checks for room: past 1,700 items in one frame the title writes over the
 * next set and then past the array (docs/re/notes/engine-limits.md).
 *
 * On: the same 6,800 blocks as 2 sets x 3,400 (set = frame & 1), and record
 * buffers of 3,400 each (+326 KB of the arena). No new GPU memory: below
 * 64 MB only about 1 MB is free. A mesh part's block is taken through D3D Lock
 * (0x16B070), which waits until the GPU is done with it, and pumplag's
 * XBOX_FIX_CONSTWAIT does the same for Grid records, so reusing a set every
 * second frame instead of every fourth can cost a wait, not a wrong picture.
 * Off: the title's own arithmetic (fix_drawpool.py keeps it in the else).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "recomp/recomp_types.h"

#define BLK_SIZE   0xE0u
#define REC_SIZE   0x60u
#define OLD_SET    0x6A4u           /* 1,700 */
#define NEW_SET    (2u * OLD_SET)   /* 3,400: 2 sets in the 4 sets' memory */

static int s_on = -1;

int ot_drawpool_on(void)
{
    if (s_on < 0) {
        const char *v = getenv("XBOX_DRAW_POOL");
        s_on = v && v[0] == '1';
        if (s_on) fprintf(stderr, "[DRAWPOOL] on: %u draw items per frame (2 sets x %u blocks), was %u\n",
                          NEW_SET, NEW_SET, OLD_SET);
    }
    return s_on;
}

/* Linear block index of (set, slot): 0 .. 6,799 either way. */
uint32_t ot_drawpool_index(uint32_t set, uint32_t slot)
{
    return ot_drawpool_on() ? (set & 1u) * NEW_SET + slot : set * OLD_SET + slot;
}

/* Byte offset of the block from r+0x1A790, as the title computes it. */
uint32_t ot_drawpool_off(uint32_t set, uint32_t slot)
{
    return ot_drawpool_index(set, slot) * BLK_SIZE;
}

/* Both record buffers together (allocated at 0x104C00, split at 0x104CA0). */
uint32_t ot_drawpool_rec_bytes(void)
{
    return (ot_drawpool_on() ? NEW_SET : OLD_SET) * REC_SIZE * 2u;
}

/* Draw items one frame can hold. */
unsigned ot_drawpool_items(void)
{
    return ot_drawpool_on() ? NEW_SET : OLD_SET;
}

/* ---- more than 65,536 course vertices: several vertex blocks (always on) ----
 *
 * A course .xbd has a list of vertex blocks: count at header +0x10, the first
 * at +0x58, each {u32 n, 8 bytes, n vertices of 32 bytes}. Models index their
 * block with u16 strip indices; model +0x10 is the block number. The title's
 * 0x0FE640 already makes one vertex buffer per block and points each model at
 * its block's buffer, but gives every buffer the FIRST block's data. Here block
 * k's data is found by walking the blocks: the next block starts after the
 * previous one's: start + 16 + 32 n (4 + 32 n rounded up to 16, relative to
 * the block's start, so it does not depend on where the file is loaded). Retail courses have one
 * block (k = 0 only), so they read exactly what the title read.
 */
uint32_t ot_vblock_base(uint32_t first, uint32_t k)
{
    uint32_t p = first, j;
    for (j = 0; j < k && p; j++) {
        uint32_t n = MEM32(p);
        if (n > 0x10000u) {
            fprintf(stderr, "[VBLOCK] block %u has %u vertices (over 65,536): blocks after it use block 0\n", j, n);
            return first;
        }
        p = p + 16u + 32u * n;      /* = start + align16(4 + 32n), relative to the block */
    }
    if (k) fprintf(stderr, "[VBLOCK] course vertex block %u at %08X (%u vertices)\n", k, p, MEM32(p));
    return p;
}

/* 0x0FE640 renumbers models in place (model+0x10: block k -> global slot) one block at a time,
   so a model moved on pass k can match again on a later pass (slot == later k) and every
   model ends on the last block. Retail courses have one block and never see it. For courses
   with more than one block, match on each model's block number as loaded; one block: the
   live field, exactly as before. */
static uint32_t s_vb_file, s_vb_n, *s_vb_orig;
void ot_vblock_snap(uint32_t file)
{
    uint32_t i, n = MEM32(file + 0x34), arr = MEM32(file + 0x7C);
    s_vb_file = 0;
    if (MEM32(file + 0x10) <= 1u || !arr || n > 0x10000u)
        return;
    free(s_vb_orig);
    s_vb_orig = (uint32_t *)malloc((n ? n : 1) * sizeof *s_vb_orig);
    if (!s_vb_orig)
        return;
    for (i = 0; i < n; i++)
        s_vb_orig[i] = MEM32(MEM32(arr + 4u * i) + 0x10);
    s_vb_file = file; s_vb_n = n;
}
int ot_vblock_match(uint32_t file, uint32_t i, uint32_t k, uint32_t live)
{
    if (file == s_vb_file && i < s_vb_n)
        return s_vb_orig[i] == k;
    return live == k;
}
