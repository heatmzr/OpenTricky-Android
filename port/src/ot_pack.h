/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_pack -- random-access reads from a file stored compressed (losslessly)
 * in chunks, for a device with little storage (the Android TV build's
 * .big files in data/audio). Made by port/tools/otpack.py; tests in
 * port/tests/ot_pack_test.c.
 *
 * File format "OTPK", all little-endian:
 *   0   8   magic "OTPK1\0\0\0" (deflate) or "OTPK2" p "\0\0" (LZMA, p = the
 *           LZMA properties byte (pb * 5 + lp) * 9 + lc)
 *   8   8   size of the original file
 *   16  4   chunk size (every chunk but the last holds this many bytes)
 *   20  4   number of chunks N
 *   24  8*(N+1)  file offset of each chunk's data; chunk i is the bytes
 *           [off[i], off[i+1]). A chunk whose stored length equals its
 *           original length is stored as is; any other is raw deflate (OTPK1) or a
 *           raw LZMA1 stream with a dictionary of one chunk (OTPK2, ot_lzma.c).
 *
 * Each handle keeps the last 4 chunks it decompressed, so the game's stream
 * reads (sequential, a few KiB each, a few streams at once) decompress each
 * chunk once. A handle is safe to use from several threads (one lock per
 * handle).
 */
#ifndef OT_PACK_H
#define OT_PACK_H

#include <stddef.h>
#include <stdint.h>

typedef struct OtPack OtPack;

/* 1 if the file open on fd starts with the OTPK magic (the position is not
 * moved). */
int ot_pack_is_packed(int fd);

/* A handle on a packed file open on fd (read access; the handle does not
 * close fd). NULL if it is not a well-formed pack. */
OtPack *ot_pack_open_fd(int fd);

/* The original file's size. */
int64_t ot_pack_size(const OtPack *p);

/* Up to len bytes of the original file from offset off into buf: the number
 * read (0 at or past the end), or -1 on a read or data error. */
int64_t ot_pack_pread(OtPack *p, void *buf, size_t len, int64_t off);

void ot_pack_close(OtPack *p);

#endif
