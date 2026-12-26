/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * alpha1_test.c -- host test of port/src/quest/ot_alpha1.h: an update from Alpha 1.
 *
 *   cc -std=c11 -Wall -I port/src/quest port/quest/tests/alpha1_test.c -o alpha1_test
 *   ./alpha1_test [file ini tablet]...   the files as Alpha 1 shipped them:
 *                 git show android-alpha.1:"port/android/assets/settings.ini" > file
 *   (makes and removes alpha1_test.* in this folder)
 */
#include <stdio.h>
#include <string.h>

/* a disk that is full from the n-th write on */
static int writes_ok = -1;
static size_t t_fwrite(const void *p, size_t s, size_t n, FILE *f)
{
    if (writes_ok == 0) return fwrite(p, 1, s * n / 2, f) / s;
    if (writes_ok > 0) writes_ok--;
    return fwrite(p, s, n, f);
}
#define fwrite t_fwrite
#include "ot_alpha1.h"
#undef fwrite

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
#define P "alpha1_test.now"
#define C "alpha1_test.copy"
static const char NEW[] = "Menus=Wide\n";

static void put(const char *path, const void *d, size_t n) { FILE *f = fopen(path, "wb"); fwrite(d, 1, n, f); fclose(f); }
static int there(const char *path) { FILE *f = fopen(path, "rb"); if (f) fclose(f); return f != NULL; }
static void clean(void) { remove(P); remove(C); remove(P ".new"); remove(C ".new"); }

/* what alpha1_file does: 0 left alone, 1 replaced, -1 failed */
static int update(int ini, int *tablet)
{
    size_t n;
    char *old = ot_alpha1_read(P, ini, &n, tablet);
    int r;
    if (!old) return 0;
    r = ot_alpha1_replace(P, C, old, n, NEW, sizeof NEW - 1);
    free(old);
    return r;
}

int main(int argc, char **argv)
{
    static char b[OT_ALPHA1_MAX], lf[OT_ALPHA1_MAX], e[OT_ALPHA1_MAX + 8];
    int i, tablet, seen = 0;
    clean();
    CHECK(update(1, &tablet) == 0 && !there(P) && !there(C), "no file: nothing made");
    for (i = 1; i + 2 < argc; i += 3) {
        FILE *f = fopen(argv[i], "rb");
        int ini = atoi(argv[i + 1]), tab = atoi(argv[i + 2]);
        size_t n, m = 0, k;
        if (!f) { CHECK(0, "%s: not found", argv[i]); continue; }
        n = fread(b, 1, sizeof b, f); fclose(f);
        for (k = 0; k < n; k++) if (b[k] != '\r') lf[m++] = b[k];
        seen++;
        /* untouched, with either line end */
        clean(); put(P, b, n);
        CHECK(update(ini, &tablet) == 1 && tablet == tab, "%s: replaced", argv[i]);
        CHECK(ot_unpack_same(P, NEW, sizeof NEW - 1), "%s: the new one is there", argv[i]);
        CHECK(ot_unpack_same(C, b, n), "%s: the old one is kept", argv[i]);
        CHECK(update(ini, &tablet) == 0, "%s: the next start changes nothing", argv[i]);
        clean(); put(P, lf, m);
        CHECK(update(ini, &tablet) == 1 && ot_unpack_same(C, lf, m), "%s: other line ends", argv[i]);
        /* the other kind of file */
        clean(); put(P, b, n);
        CHECK(update(!ini, &tablet) == 0 && ot_unpack_same(P, b, n) && !there(C), "%s: not under the other name", argv[i]);
        /* any one character changed, added or gone: the player's */
        for (k = 0; k < n; k += 1 + n / 60) {
            if (b[k] == '\r') continue;
            memcpy(e, b, n); e[k] ^= 1;
            put(P, e, n);
            CHECK(update(ini, &tablet) == 0 && ot_unpack_same(P, e, n) && !there(C), "%s: byte %u changed", argv[i], (unsigned)k);
        }
        memcpy(e, b, n); e[n] = '\n'; put(P, e, n + 1);
        CHECK(update(ini, &tablet) == 0 && !there(C), "%s: a line added", argv[i]);
        put(P, b, n - 3);
        CHECK(update(ini, &tablet) == 0 && !there(C), "%s: cut short", argv[i]);
        /* the disk is full at the copy, then at the new file */
        for (k = 0; k < 2; k++) {
            clean(); put(P, b, n);
            writes_ok = (int)k;
            CHECK(update(ini, &tablet) == -1, "%s: full disk %u is reported", argv[i], (unsigned)k);
            writes_ok = -1;
            CHECK(ot_unpack_same(P, b, n), "%s: full disk %u: the old one is whole", argv[i], (unsigned)k);
            CHECK(there(C) == (int)k && !there(P ".new") && !there(C ".new"), "%s: full disk %u: nothing half", argv[i], (unsigned)k);
            CHECK(update(ini, &tablet) == 1 && ot_unpack_same(P, NEW, sizeof NEW - 1) && ot_unpack_same(C, b, n),
                  "%s: full disk %u: done at the next start", argv[i], (unsigned)k);
        }
        /* a copy that is already there stays */
        clean(); put(P, b, n); put(C, "mine", 4);
        CHECK(update(ini, &tablet) == 1 && ot_unpack_same(C, "mine", 4), "%s: a file with the copy's name stays", argv[i]);
    }
    CHECK(seen == 8, "all eight files given, got %d", seen);
    memset(e, 'x', sizeof b); clean(); put(P, e, sizeof b);
    CHECK(update(1, &tablet) == 0 && there(P), "a big file is left alone");
    clean();
    printf("alpha1_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
