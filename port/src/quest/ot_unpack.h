/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_unpack.h -- write a file that comes with the app into its files folder.
 *
 * Compared by content, not size: an update can change a file and keep its
 * length. Written beside the target and renamed over it, so a full disk or a
 * stopped app leaves the old file (or none), never half of the new one.
 * No Android or SDL here: tested on the PC by port/quest/tests/unpack_test.c.
 */
#ifndef OT_UNPACK_H
#define OT_UNPACK_H

#include <stdio.h>
#include <string.h>
#include <errno.h>

/* 1: `path` holds exactly these bytes. */
static int ot_unpack_same(const char *path, const void *data, size_t size)
{
    const unsigned char *p = (const unsigned char *)data;
    unsigned char buf[16384];
    size_t at = 0, n;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        if (n > size - at || memcmp(buf, p + at, n) != 0) { fclose(f); return 0; }
        at += n;
    }
    n = (size_t)ferror(f);
    fclose(f);
    return !n && at == size;
}

/* 1 written, 0 already the same, -1 failed (errno says why; `path` unchanged). */
static int ot_unpack_write(const char *path, const void *data, size_t size)
{
    char tmp[1500];
    FILE *f;
    int ok;
    if (ot_unpack_same(path, data, size)) return 0;
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.new", path) >= sizeof tmp) return -1;
    if (!(f = fopen(tmp, "wb"))) return -1;
    ok = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0) ok = 0;             /* a full disk can show only here */
#ifdef _WIN32
    if (ok) remove(path);                   /* the PC test: rename doesn't replace there */
#endif
    if (ok && rename(tmp, path) == 0) return 1;
    { int e = errno; remove(tmp); errno = e; }
    return -1;
}

#endif
