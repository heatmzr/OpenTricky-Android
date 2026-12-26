/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_alpha1.h -- settings files left by Alpha 1, after an update.
 *
 * The app writes settings.ini and "SSX Tricky env.txt" on the first run only,
 * so after an update Alpha 1's defaults would stay (4:3 menus, a locked frame
 * rate row). A file that is still exactly the one Alpha 1 came with holds no
 * choice of the player's: it is kept as a copy and the new one takes its place.
 * A file with any change in it stays as it is. Alpha 1 never wrote these files
 * again after the first run. Line ends don't count as a change.
 * No Android or SDL here: tested by port/quest/tests/alpha1_test.c.
 */
#ifndef OT_ALPHA1_H
#define OT_ALPHA1_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "ot_unpack.h"

#define OT_ALPHA1_MAX 65536u            /* a bigger file isn't one of these */

/* The eight files in the published Alpha 1 apps, without CR: length, FNV-1a.
 * ini: settings.ini, else the env file; tablet: the tablet's own. */
static const struct { uint32_t size; uint64_t fnv; char ini, tablet; } k_alpha1[] = {
    { 4787u, 0x2C7FC2EAABD27B43ull, 0, 0 },     /* phone */
    { 1722u, 0xBD63307113871B8Bull, 1, 0 },
    { 4170u, 0x05968016227F168Dull, 0, 1 },     /* tablet (in the phone app) */
    { 1821u, 0x7A39DEDF3FE4EF4Eull, 1, 1 },
    { 4738u, 0x1024016A51AA65B7ull, 0, 0 },     /* Quest */
    { 1159u, 0xBFD39A635438D860ull, 1, 0 },
    { 2167u, 0xE6D29FA29F0713BAull, 0, 0 },     /* TV */
    { 1338u, 0x63015CF20004C9AFull, 1, 0 },
};

/* The file's bytes if it is one of Alpha 1's (free() them), else NULL. */
static char *ot_alpha1_read(const char *path, int ini, size_t *size, int *tablet)
{
    FILE *f = fopen(path, "rb");
    char *b;
    size_t n, i;
    uint32_t len = 0;
    uint64_t h = 0xCBF29CE484222325ull;
    int bad;
    if (!f) return NULL;
    if (!(b = (char *)malloc(OT_ALPHA1_MAX))) { fclose(f); return NULL; }
    n = fread(b, 1, OT_ALPHA1_MAX, f);
    bad = ferror(f) || n == OT_ALPHA1_MAX;
    fclose(f);
    for (i = 0; i < n; i++) {
        if (b[i] == '\r') continue;
        h = (h ^ (unsigned char)b[i]) * 0x100000001B3ull;
        len++;
    }
    for (i = 0; !bad && i < sizeof k_alpha1 / sizeof k_alpha1[0]; i++)
        if (k_alpha1[i].size == len && k_alpha1[i].fnv == h && k_alpha1[i].ini == (ini != 0)) {
            *size = n;
            *tablet = k_alpha1[i].tablet;
            return b;
        }
    free(b);
    return NULL;
}

/* old: what ot_alpha1_read gave; copy: where it is kept; data: the new file.
 * 1 replaced, -1 not (errno says why; `path` unchanged). The copy comes first,
 * and both are written beside their place and renamed, so there is a whole
 * file at `path` at every moment. A copy that is already there stays. */
static int ot_alpha1_replace(const char *path, const char *copy, const void *old, size_t old_size,
                             const void *data, size_t size)
{
    FILE *f = fopen(copy, "rb");
    if (f) fclose(f);
    else if (ot_unpack_write(copy, old, old_size) < 0) return -1;
    return ot_unpack_write(path, data, size) < 0 ? -1 : 1;
}

#endif
