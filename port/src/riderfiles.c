/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * riderfiles.c -- custom rider models and textures from a folder (riderfiles.h).
 *
 * Off by default, and then nothing is hooked. With XBOX_RIDER_FILES=<folder>
 * (or =1 for <game folder>\riders), a rider file the game opens from its
 * data\char\ tree, e.g.
 *
 *     data\char\mdlxbx.big      (the rider models, one .mxf each)
 *     data\char\texxbx.big      (their textures)
 *
 * is served from <folder>\data\char\... when that file exists there, and from
 * the disc otherwise. Only data\char\ is looked at: courses, menus and sounds
 * always come from the disc (or AltTracks). The replacement archives are made
 * on the player's own machine from their own disc by port/tools (mxf.py,
 * rider_designs.py); nothing of the game is shipped. Textures alone are
 * simpler as designs (nv2a_designs.c); this is for changed meshes.
 * See docs/custom-riders.md.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "xbox_file_hook.h"
#include "riderfiles.h"

static char s_root[1024];

/* "D:\data\char\mdlxbx.big" -> "<root>/data/char/mdlxbx.big"; 0 for any other tree */
static int host_path(const char *xbox_path, char *out, size_t cap)
{
    const char *p = strstr(xbox_path, ":\\");
    size_t n, i;
    if (!s_root[0]) return 0;
    p = p ? p + 2 : xbox_path;
    while (*p == '\\' || *p == '/') p++;
    for (i = 0; i < 10; i++) {                        /* "data\char\" */
        char c = p[i] == '/' ? '\\' : (char)tolower((unsigned char)p[i]);
        if (c != "data\\char\\"[i]) return 0;
    }
    if (strstr(p, "..")) return 0;
    n = (size_t)snprintf(out, cap, "%s/", s_root);
    if (n >= cap || n + strlen(p) + 1 > cap) return 0;
    for (i = 0; p[i]; i++) out[n + i] = p[i] == '\\' ? '/' : (char)tolower((unsigned char)p[i]);
    out[n + i] = 0;
    return 1;
}

static int match(const char *xbox_path)
{
    char p[1200];
    FILE *f;
    if (!host_path(xbox_path, p, sizeof p) || !(f = fopen(p, "rb"))) return 0;
    fclose(f);
    return 1;
}

static void *rewrite(const char *xbox_path, const void *data, uint32_t size, uint32_t *out_size)
{
    char p[1200];
    FILE *f;
    long n;
    void *buf = NULL;
    (void)data; (void)size;
    if (!host_path(xbox_path, p, sizeof p) || !(f = fopen(p, "rb"))) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 &&
        (buf = malloc((size_t)n)) != NULL && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf); buf = NULL;
    }
    fclose(f);
    if (buf) {
        *out_size = (uint32_t)n;
        printf("RiderFiles: %s served from %s (%ld bytes)\n", xbox_path, p, n);
    }
    return buf;
}

/* customlook.c: rider files from <root>/data/char from now on ("" = the disc's
 * again). Takes effect at the next open of a rider file; the game opens
 * mdlxbx.big once, at start, so call this before that or restart. Installs
 * the file hook the first time it is asked. */
void riderfiles_set_root(const char *root)
{
    static int hooked;
    size_t i;
    char tmp[sizeof s_root];
    snprintf(tmp, sizeof tmp, "%s", root ? root : "");
    memcpy(s_root, tmp, sizeof s_root);
    for (i = 0; s_root[i]; i++) if (s_root[i] == '\\') s_root[i] = '/';
    while (i > 1 && s_root[i - 1] == '/') s_root[--i] = 0;
    if (s_root[0] && !hooked) {
        hooked = 1;
        xbox_file_add_hook_large(match, rewrite);
    }
    if (s_root[0]) printf("RiderFiles: rider files from %s/data/char\n", s_root);
    else printf("RiderFiles: rider files from the disc\n");
}

void riderfiles_init(void)
{
    const char *e = getenv("XBOX_RIDER_FILES");
    if (!e || !e[0] || !strcmp(e, "0") || !strcmp(e, "off") || !strcmp(e, "OFF")) return;
    if (!strcmp(e, "1")) {
#ifdef _WIN32
        char exe[MAX_PATH], *slash;
        DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
        if (!n || n >= sizeof exe) return;
        slash = strrchr(exe, '\\');
        if (slash) *slash = 0;
        snprintf(s_root, sizeof s_root, "%s/riders", exe);
#else
        snprintf(s_root, sizeof s_root, "riders");
#endif
    } else {
        snprintf(s_root, sizeof s_root, "%s", e);
    }
    riderfiles_set_root(s_root);
}
