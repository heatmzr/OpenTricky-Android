/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * unpack_test.c -- host test of port/src/quest/ot_unpack.h: files the app brings.
 *
 *   cc -std=c11 -Wall -I port/src/quest port/quest/tests/unpack_test.c -o unpack_test
 *   ./unpack_test            (makes and removes unpack_test.tmp* in this folder)
 */
#include <stdio.h>
#include <string.h>

/* a disk that fills up: fwrite stops early, or fclose reports it */
static long room = -1;
static int  bad_close;
static size_t t_fwrite(const void *p, size_t s, size_t n, FILE *f)
{
    size_t k = s * n;
    if (room >= 0 && k > (size_t)room) k = (size_t)room;
    return fwrite(p, 1, k, f) / s;
}
static int t_fclose(FILE *f) { int r = fclose(f); return bad_close ? -1 : r; }
#define fwrite t_fwrite
#define fclose t_fclose
#include "ot_unpack.h"
#undef fwrite
#undef fclose

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, m); fails++; } } while (0)
#define P "unpack_test.tmp"

static int holds(const char *want)
{
    char b[64]; size_t n; FILE *f = fopen(P, "rb");
    if (!f) return 0;
    n = fread(b, 1, sizeof b, f); fclose(f);
    return n == strlen(want) && !memcmp(b, want, n);
}
static int left_over(void) { FILE *f = fopen(P ".new", "rb"); if (f) fclose(f); return f != NULL; }

int main(void)
{
    remove(P); remove(P ".new");
    CHECK(ot_unpack_write(P, "old1", 4) == 1 && holds("old1"), "first copy");
    CHECK(ot_unpack_write(P, "old1", 4) == 0, "the same: left alone");
    CHECK(ot_unpack_write(P, "new2", 4) == 1 && holds("new2"), "same size, other content: replaced");
    CHECK(ot_unpack_write(P, "longer", 6) == 1 && holds("longer"), "longer: replaced");
    CHECK(ot_unpack_write(P, "lon", 3) == 1 && holds("lon"), "shorter: replaced");
    room = 2;
    CHECK(ot_unpack_write(P, "update", 6) < 0, "disk full: reported");
    CHECK(holds("lon") && !left_over(), "disk full: the old file is whole, nothing left over");
    room = -1; bad_close = 1;
    CHECK(ot_unpack_write(P, "update", 6) < 0 && holds("lon") && !left_over(), "disk full at close: the same");
    bad_close = 0;
    CHECK(ot_unpack_write(P, "update", 6) == 1 && holds("update"), "room again: updated");
    CHECK(ot_unpack_write(P, "", 0) == 1 && holds(""), "an empty file");
    CHECK(ot_unpack_write("unpack_test.none/x", "a", 1) < 0, "no folder: reported");
    remove(P);
    printf(fails ? "%d failed\n" : "unpack_test: all passed\n", fails);
    return fails != 0;
}
