/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * distfog -- distance fog that follows the draw radius. See distfog.h.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "recomp/recomp_types.h"
#include "distfog.h"
#include "../../xboxrecomp/src/kernel/xbox_logstats.h"

void sub_00105CE0(void);    /* SceneRenderer_RenderFrame (thiscall gfx, ret) */

#define APP_GLOBAL   0x001E3C7Cu
#define FOG_DENS     0x15928u                 /* gfx: fog density, current */
#define FOG_THICK    0x0019CFA4u              /* heavy-weather threshold (2e-5) */

static int   s_on;
static float s_edge = 0.35f, s_fixed;
static struct {
    unsigned frames, weather, logged, calls;
    float title, used, radius;
} s;

static float rdf(uint32_t va) { float f; uint32_t u = MEM32(va); memcpy(&f, &u, 4); return f; }
static void  wrf(uint32_t va, float f) { uint32_t u; memcpy(&u, &f, 4); MEM32(va) = u; }

/* The density for the radius in use now; 0 outside a race. */
static float want_now(void)
{
    uint32_t g = MEM32(APP_GLOBAL), lvl = g ? MEM32(g + 0x72Cu) : 0, cfg;
    float r;
    /* a level is loaded (races and Freeride alike; lvl+0x1C, the race, is 0 in Freeride) */
    if (!lvl || !(cfg = MEM32(lvl + 0x2Cu))) return 0.0f;
    r = rdf(cfg + ((int32_t)MEM32(lvl + 0x298u) > 1 ? 0x64u : 0x60u));
    if (!(r > 1000.0f && r < 1e7f)) return 0.0f;
    s.radius = r;
    if (s_fixed > 0.0f) return s_fixed;
    return -logf(s_edge) / r;
}

static void hook_distfog_00105CE0(void)
{
    uint32_t gfx = g_ecx;
    float d0 = 0.0f, thr0 = 0.0f, want = 0.0f;
    int sw = 0;
    if (!s.calls++) { fprintf(stderr, "[DISTFOG] first frame render seen\n"); xbox_log_flush(); }
    if (gfx && (want = want_now()) > 0.0f) {
        d0 = rdf(gfx + FOG_DENS); thr0 = rdf(FOG_THICK);
        if (!(d0 > 0.0f && d0 <= thr0)) s.weather++;
        else if (want > d0) {
            wrf(gfx + FOG_DENS, want);
            wrf(FOG_THICK, thr0 - d0 + want);
            sw = 1;
        }
    }
    sub_00105CE0();
    if (sw) {
        float after = rdf(gfx + FOG_DENS);
        wrf(gfx + FOG_DENS, d0 + (after - want));   /* keep the title's easing step */
        wrf(FOG_THICK, thr0);
        s.frames++; s.title = d0; s.used = want;
        if (!s.logged || (xbox_log_stats() && s.frames % 3600u == 0)) {
            s.logged = 1;
            fprintf(stderr, "[DISTFOG] density %.3g (title %.3g), radius %.0f, %u frames, weather frames left alone %u\n",
                    want, d0, s.radius, s.frames, s.weather);
            xbox_log_flush();
        }
    }
}

static void at_exit(void)
{
    fprintf(stderr, "[DISTFOG] exit: %u frames fogged, last density %.3g (title %.3g), radius %.0f, weather frames %u\n",
            s.frames, s.used, s.title, s.radius, s.weather);
    xbox_log_flush();
}

void distfog_init(void)
{
    const char *e = getenv("XBOX_DIST_FOG");
    if (e && e[0] && strcmp(e, "0") && _stricmp(e, "off")) {
        double f = atof(e);
        s_on = 1;
        if (f > 0.0 && f < 1e-2) s_fixed = (float)f;   /* a density; "1" / "auto": follow the radius */
    }
    e = getenv("XBOX_DIST_FOG_EDGE");
    if (e && e[0]) { float f = (float)atof(e); if (f >= 0.05f && f <= 0.95f) s_edge = f; }
    if (!s_on) return;
    atexit(at_exit);
    if (s_fixed > 0.0f) fprintf(stderr, "[DISTFOG] on: fixed density %.3g\n", s_fixed);
    else fprintf(stderr, "[DISTFOG] on: %.2f of a colour left at the draw radius\n", s_edge);
}

void (*distfog_lookup(unsigned int xbox_va))(void)
{
    if (s_on && xbox_va == 0x00105CE0u) return hook_distfog_00105CE0;
    return 0;
}
