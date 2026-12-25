/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_lzma -- a small decoder for raw LZMA1 data (the "lzma" format's payload
 * without its 13-byte header), written from the published LZMA
 * specification. Used by ot_pack.c for OTPK2 chunks (port/tools/otpack.py
 * --lzma, Python's lzma module with FORMAT_RAW and FILTER_LZMA1).
 *
 * Each call decodes one independent stream, starting with an empty
 * dictionary, into exactly out_len bytes. A stream may end with the end
 * marker after those bytes (it is not read). No allocation: the caller
 * passes a work area of OT_LZMA_WORK(lc, lp) bytes.
 */
#ifndef OT_LZMA_H
#define OT_LZMA_H

#include <stddef.h>
#include <stdint.h>

/* bytes of work area for literal-context bits lc and position bits lp */
#define OT_LZMA_WORK(lc, lp) ((size_t)(1847 + (0x300u << ((lc) + (lp)))) * sizeof(uint16_t))

/* Decode src[0..src_len) into out[0..out_len). lc 0..8, lp 0..4, pb 0..4.
 * 0 when exactly out_len bytes came out, -1 on damaged or short data. */
int ot_lzma_decode(unsigned char *out, size_t out_len, const unsigned char *src, size_t src_len,
                   int lc, int lp, int pb, void *work);

#endif
