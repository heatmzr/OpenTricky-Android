/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * alttracks.c -- alternate tracks: a track pack on disk in place of a course (AltTracks=...).
 *
 * Off by default, and then nothing is hooked. With XBOX_ALTTRACKS=<pack>
 * (AltTracks=<pack> in settings.ini, a hidden key), any game file that has
 * a counterpart in
 *
 *     <game folder>\alttracks\<pack>\<path on the disc>
 *     e.g. alttracks\<pack>\data\models\untrack.big
 *
 * is served from there instead of the disc. The disc stays untouched. A pack is
 * made by the player, on their own machine, from their own disc; nothing of the
 * game is shipped. XBOX_ALTTRACKS_DIR names another folder holding the files
 * (its own data\... tree); a relative one is taken from the game's folder.
 *
 * A pack replaces a course: it keeps that course's place in the menus, its
 * models, sky, sounds and effects, with its own terrain, race line and AI paths.
 * See docs/custom-tracks.md.
 *
 * XBOX_ALTTRACKS_LIFT=<lift id> ([Game] AltTracksLift, hidden): files under
 * <root>/lifts/<lift id>/data/... are served first, the others from
 * <root>/data/... as above. A pack with lifts has one untrack.big per lift
 * there: the same world with its race line and AI paths starting at that
 * lift's top, and the game starts the rider on the race line's start.
 *
 * XBOX_ALTTRACKS_LIFTRIDE=1 ([Game] AltTracksLiftRide, hidden, default off):
 * lift to lift. In Freeride on the replaced course (course 7, mode 1), riding
 * into a lift's bottom station puts the player at the top of that lift, facing
 * down its run: the game's own placement Rider_PlaceAt 0x0344A0 (as its race
 * start and respawn use it) and camera cut 0x078100, called after the race
 * tick 0x0AD4A0 (InGameState vt+0x14, an indirect call: only
 * recomp_lookup_manual sees it). Stations: <root>/lifts/lifts.txt, one line per
 * lift: id, bottom x y z, top x y z (game cm), heading (rad), then the label
 * the menus show (optional; the id if missing). Off, the tick hook is not
 * handed out at all. Addresses and fields: docs/re/notes/respawn-teleport.md.
  */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>                /* elsewhere the port's shim: GetModuleFileNameA */
#include <math.h>
#include <dirent.h>
#include "xbox_file_hook.h"
#include "recomp/recomp_types.h"
#include "alttracks.h"

#ifdef _WIN32
void d3d8_RequestScreenshot(const wchar_t *path);
int  d3d8_ScreenshotPending(void);
int  d3d8_RequestShownShot(const wchar_t *path, unsigned n, const wchar_t *notes);
int  d3d8_ShownShotBusy(void);

/* Tests only: XBOX_ALTTRACKS_SHOTS=<path prefix>, XBOX_ALTTRACKS_SHOT_AT=s,s,...
 * (seconds after start): screenshots of the image shown, without a key.
 * XBOX_ALTTRACKS_SHOTS_SHOWN=1 (default off): the image as shown in the
 * window, at the window's size (d3d8_RequestShownShot), instead of the
 * scene at the render size (640x480). */
static DWORD WINAPI shot_thread(LPVOID arg)
{
    const char *pre = getenv("XBOX_ALTTRACKS_SHOTS"), *a = getenv("XBOX_ALTTRACKS_SHOT_AT");
    const char *sh = getenv("XBOX_ALTTRACKS_SHOTS_SHOWN");
    int shown = sh && sh[0] == '1';
    DWORD t0 = GetTickCount();
    (void)arg;
    while (a && *a) {
        double at = strtod(a, (char **)&a);
        wchar_t path[MAX_PATH];
        while (*a == ',' || *a == ' ') a++;
        while (GetTickCount() - t0 < (DWORD)(at * 1000.0)) Sleep(50);
        while (shown ? d3d8_ShownShotBusy() : d3d8_ScreenshotPending()) Sleep(10);
        _snwprintf(path, MAX_PATH, L"%hs%05.1f.png", pre, at);
        path[MAX_PATH - 1] = 0;
        if (shown) { while (!d3d8_RequestShownShot(path, 1, NULL)) Sleep(10); }
        else d3d8_RequestScreenshot(path);
    }
    return 0;
}
#endif

static char s_root[1024];           /* folder with the replacement data\... tree */
static char s_lift[64];             /* the lift served now, "" = none; at first XBOX_ALTTRACKS_LIFT */
static char s_lift_set[64];         /* XBOX_ALTTRACKS_LIFT as set, for Freeride after a race */
static int s_routes;                /* a route pack: <root>/<route>/data/..., no <root>/data (see routes_load) */
static int s_ride, s_test_at;       /* lift to lift (end of the file) */
static int s_chairs;                /* moving lift chairs (end of the file) */
static int s_ch_load;               /* the course was read again: find the chairs again */
static int s_race;                  /* XBOX_ALTTRACKS_RACE=1: race the pack (venue section) */
static void chairs_init(void);
/* The mountain picker (end of the file; only with s_ride): 1 the pack, 0 the
 * built-in tracks. s_builtin is set at each venue pick: in Freeride with
 * "Built-in tracks" nothing is served, so Untracked is the disc's own again. */
static int s_mountain = 1, s_builtin;
static char s_pack_name[32];        /* the pack's name for the picker: its folder name, capitalised */
/* More than one pack in the picker (alttracks/packs.txt, optional): pack 0 is the
 * AltTracks one; picking a mountain points s_root at that pack and loads its lifts. */
#define PACK_MAX 3
static char s_packs_root[PACK_MAX][1024], s_packs_label[PACK_MAX][32], s_packs_file[1100];
static int s_npacks, s_pack_cur;
static void ride_load(void);
static void packs_load(int picker);

static int ci_eq(const char *a, const char *b, size_t n)   /* n = (size_t)-1: whole strings */
{
    size_t i;
    for (i = 0; i < n; i++) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 1;
}

/* "D:\data\models\untrack.big" -> "<root>/data/models/untrack.big"
 * (lift: "<root>/lifts/<lift>/data/models/untrack.big") */
static int host_path_in(const char *xbox_path, char *out, size_t cap, int lift)
{
    const char *p = strstr(xbox_path, ":\\"), *q;
    size_t n, i;
    if (!s_root[0] || (lift && !s_lift[0])) return 0;
    p = p ? p + 2 : xbox_path;
    while (*p == '\\' || *p == '/') p++;
    q = p;
    if (!ci_eq(q, "data", 4)) return 0;            /* only the game's data tree */
    n = (size_t)snprintf(out, cap, lift ? (s_routes ? "%s/%s" : "%s/lifts/%s") : "%s", s_root, s_lift);
    if (n >= cap || n + 1 + strlen(q) + 1 > cap) return 0;
    out[n++] = '/';
    for (i = 0; q[i]; i++) out[n + i] = q[i] == '\\' ? '/' : (char)tolower((unsigned char)q[i]);
    out[n + i] = 0;
    return 1;
}

static int file_exists(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

/* The lift's copy if there is one, else the base copy. */
static int host_path(const char *xbox_path, char *out, size_t cap)
{
    if (host_path_in(xbox_path, out, cap, 1) && file_exists(out)) return 1;
    return host_path_in(xbox_path, out, cap, 0);
}

/* The folder whose data/ is served for Untracked, for other modules (alttracks.h). Set
 * where that is decided (start-up, each venue pick), on the game's thread; read by the
 * render thread: a finished text in one of two buffers, then the pointer. */
static char s_served_buf[2][1100];
static const char *s_served;

static void served_update(void)
{
    static int k;
    char q[1200];
    if (s_builtin || !s_root[0] || (s_routes && !s_lift[0])) { __atomic_store_n(&s_served, NULL, __ATOMIC_RELEASE); return; }
    k ^= 1;
    snprintf(s_served_buf[k], sizeof s_served_buf[k], s_routes ? "%s/%s" : "%s", s_root, s_lift);
    __atomic_store_n(&s_served, host_path("D:\\data\\models\\untrack.big", q, sizeof q) && file_exists(q)
                     ? s_served_buf[k] : NULL, __ATOMIC_RELEASE);
}

const char *alttracks_served_root(void)
{
    const char *p = __atomic_load_n(&s_served, __ATOMIC_ACQUIRE);
    return p && MEM32(0x001DEC90u) == 7u ? p : NULL;      /* the current course: Untracked */
}

static int match(const char *xbox_path)
{
    char p[1200];
    if (s_builtin) return 0;
    return host_path(xbox_path, p, sizeof p) && file_exists(p);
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
        if (strstr(p, "untrack.big")) s_ch_load = 1;
        printf("AltTracks: %s served from %s (%ld bytes)\n", xbox_path, p, n);
    }
    return buf;
}

void alttracks_init(void)
{
    const char *e = getenv("XBOX_ALTTRACKS"), *d = getenv("XBOX_ALTTRACKS_DIR"), *l = getenv("XBOX_ALTTRACKS_LIFT");
    size_t i;
#ifdef _WIN32
    if (getenv("XBOX_ALTTRACKS_SHOTS") && getenv("XBOX_ALTTRACKS_SHOT_AT"))
        CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
#endif
    if (!e || !e[0] || ci_eq(e, "off", (size_t)-1) || !strcmp(e, "0")) return;
    for (i = 0; e[i]; i++)                                  /* a plain folder name only */
        if (!isalnum((unsigned char)e[i]) && e[i] != '_' && e[i] != '-') return;
    {   /* XBOX_ALTTRACKS_DIR, or alttracks/<name>; a relative path is taken from the
         * game's folder (beside the .exe; on Android and the Quest the app's files
         * folder, where the game data lives), not from the working directory */
        char exe[1024], *slash;
        DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
        int rel;
        if (!n || n >= sizeof exe) exe[0] = 0;
        for (slash = exe; *slash; slash++) if (*slash == '\\') *slash = '/';
        if ((slash = strrchr(exe, '/')) != NULL) *slash = 0; else exe[0] = 0;
        if (!d || !d[0]) d = NULL;
        rel = !d || !(d[0] == '/' || d[0] == '\\' || strstr(d, ":/") || strstr(d, ":\\"));   /* C:\, sdmc:/ */
        {   /* XBOX_ALTTRACKS_PACKS, or alttracks/packs.txt beside the game */
            const char *pf = getenv("XBOX_ALTTRACKS_PACKS");
            if (pf && pf[0]) snprintf(s_packs_file, sizeof s_packs_file, "%s", pf);
            else snprintf(s_packs_file, sizeof s_packs_file, "%s%salttracks/packs.txt", exe, exe[0] ? "/" : "");
        }
        if (rel && exe[0]) {
            if (d) snprintf(s_root, sizeof s_root, "%s/%s", exe, d);
            else snprintf(s_root, sizeof s_root, "%s/alttracks/%s", exe, e);
        } else if (d) {
            snprintf(s_root, sizeof s_root, "%s", d);
        } else {
            snprintf(s_root, sizeof s_root, "alttracks/%s", e);
        }
    }
    for (i = 0; s_root[i]; i++) if (s_root[i] == '\\') s_root[i] = '/';
    if (l && l[0] && !ci_eq(l, "off", (size_t)-1) && strlen(l) < sizeof s_lift) {
        for (i = 0; l[i]; i++)                              /* a plain folder name only */
            if (!isalnum((unsigned char)l[i]) && l[i] != '_' && l[i] != '-') break;
        if (!l[i]) snprintf(s_lift, sizeof s_lift, "%s", l);
    }
    snprintf(s_lift_set, sizeof s_lift_set, "%s", s_lift);
    xbox_file_add_hook_large(match, rewrite);
    snprintf(s_pack_name, sizeof s_pack_name, "%s", e);    /* the picker's name for the pack */
    s_pack_name[0] = (char)toupper((unsigned char)s_pack_name[0]);
    printf("AltTracks: %s (files from %s%s%s)\n", e, s_root, s_lift[0] ? ", lift " : "", s_lift);
    {
        const char *r = getenv("XBOX_ALTTRACKS_LIFTRIDE"), *t = getenv("XBOX_ALTTRACKS_LIFTRIDE_TEST");
        s_ride = r && r[0] == '1';
        if (t && t[0]) s_test_at = atoi(t);
        if (s_ride) ride_load();
        packs_load(r && r[0] == '1');
    }
    chairs_init();
    {
        const char *rc = getenv("XBOX_ALTTRACKS_RACE");
        s_race = rc && rc[0] == '1';
        if (s_race) printf("AltTracks: races on the pack on\n");
    }
    served_update();
}

/* ── Lift to lift (XBOX_ALTTRACKS_LIFTRIDE) ─────────────────────────── */
void sub_000AD4A0(void);            /* InGameState_Tick, thiscall, ret */
void sub_000344A0(void);            /* Rider_PlaceAt(pos*, vel*, heading, height, noGround), ret 20 */
void sub_00078100(void);            /* Camera_Cut, thiscall cam, ret */

#define APP_GLOBAL   0x001E3C7Cu
#define CUR_COURSE   0x001DEC90u
#define CUR_MODE     0x001DEC94u
#define COURSE_UNTRACKED 7u
#define MODE_FREERIDE    1u
#define R_POS    0x170u            /* rider fields (respawn-teleport.md section 3) */
#define R_VIEW   0x038u
#define R_PCACHE 0x3D4u
#define R_LCACHE 0x3F4u
#define R_FINISH 0x448u
#define R_PHYS   0x454u            /* 1 air, 2 ground, 4 reset / start gate, 5-6 falls */
#define R_EVENT  0x458u            /* 22 reset fade */
#define ZONE_R   800.0f            /* bottom station: 8 m around it (at 20 m it fired as the rider reached the station area);
                                     * XBOX_ALTTRACKS_LIFTRIDE_ZONE=<metres> for tuning */
static float s_zone_r = ZONE_R;
#define ZONE_DZ  1500.0f

typedef struct { char id[32], label[32]; float bot[3], top[3], heading; } Lift;
static Lift s_lifts[16];
static int s_nlifts, s_ride, s_inzone = -1, s_test_at = -1, s_test_n, s_last = -1;
static char s_desc[16][256];        /* lifts/descriptions.txt: id<TAB>text, for the venue's text box */
static unsigned s_ticks, s_cool, s_watch;
static Lift s_approach;             /* tests: XBOX_ALTTRACKS_LIFTRIDE_APPROACH="x y z heading" */
static int s_have_approach;
static recomp_func_t s_next_tick;

static int routes_load(void);

static void ride_load(void)
{
    char p[1200], line[256], q[1300];
    FILE *f;
    /* without the files the mode is off and the menus stay as the game has them
     * (the setting on but no pack files) */
    snprintf(q, sizeof q, "%s/data/models/untrack.big", s_root);
    s_routes = 0;
    if (!(f = fopen(q, "rb"))) {
        if (routes_load()) return;
        printf("AltTracks: lift ride off, no %s\n", q); s_ride = 0; return;
    }
    fclose(f);
    snprintf(p, sizeof p, "%s/lifts/lifts.txt", s_root);
    if (!(f = fopen(p, "rb"))) { printf("AltTracks: lift ride off, no %s\n", p); s_ride = 0; return; }
    while (fgets(line, sizeof line, f) && s_nlifts < 16) {
        Lift *L = &s_lifts[s_nlifts];
        FILE *b;
        int used = 0;
        char *lab, *e;
        if (line[0] == '#') continue;
        if (sscanf(line, "%31s %f %f %f %f %f %f %f%n", L->id, &L->bot[0], &L->bot[1], &L->bot[2],
                   &L->top[0], &L->top[1], &L->top[2], &L->heading, &used) != 8) continue;
        for (lab = line + used; *lab == ' ' || *lab == '\t'; lab++) {}      /* the label: the rest of the line */
        for (e = lab + strlen(lab); e > lab && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
        snprintf(L->label, sizeof L->label, "%s", lab);
        snprintf(q, sizeof q, "%s/lifts/%s/data/models/untrack.big", s_root, L->id);
        if (!(b = fopen(q, "rb"))) { printf("AltTracks: lift %s left out, no %s\n", L->id, q); continue; }
        fclose(b);
        s_nlifts++;
    }
    fclose(f);
    if (!s_nlifts) s_ride = 0;
    snprintf(q, sizeof q, "%s/lifts/descriptions.txt", s_root);
    if (s_ride && (f = fopen(q, "rb")) != NULL) {
        int nd = 0;
        while (fgets(line, sizeof line, f)) {
            char *tab = strchr(line, '\t'), *e;
            int i;
            if (line[0] == '#' || !tab) continue;
            *tab++ = 0;
            for (e = tab + strlen(tab); e > tab && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
            for (i = 0; i < s_nlifts; i++)
                if (!strcmp(s_lifts[i].id, line)) { snprintf(s_desc[i], sizeof s_desc[i], "%s", tab); nd++; }
        }
        fclose(f);
        printf("AltTracks: %d lift descriptions from %s\n", nd, q);
    }
    {
        const char *t = getenv("XBOX_ALTTRACKS_LIFTRIDE_APPROACH");
        if (s_ride && t && sscanf(t, "%f %f %f %f", &s_approach.top[0], &s_approach.top[1],
                                  &s_approach.top[2], &s_approach.heading) == 4) s_have_approach = 1;
    }
    {
        const char *z = getenv("XBOX_ALTTRACKS_LIFTRIDE_ZONE");
        if (z && atof(z) >= 1.0 && atof(z) <= 60.0) s_zone_r = (float)(atof(z) * 100.0);
    }
    printf("AltTracks: lift ride %s, %d lifts from %s (station zone %.0f m)\n", s_ride ? "on" : "off", s_nlifts, p,
           s_zone_r / 100.0f);
}

/* A route pack: no data/ of its own, one folder per route, each with
 * data/models/untrack.big (a whole world, its race line starting where that route
 * starts) and optionally title.txt (one line: the carousel label; else the folder
 * name). The carousel lists the routes (sorted, up to 9); the other places keep the
 * disc's Untracked. Routes have no lift stations, so lift to lift never fires.
 * An optional <route>/description.txt (first line) is the venue box text. */
static int routes_load(void)
{
    DIR *dir = opendir(s_root);
    struct dirent *de;
    char q[1300], line[128];
    int i, j;
    if (!dir) return 0;
    s_nlifts = 0;
    while ((de = readdir(dir)) != NULL && s_nlifts < 9) {
        FILE *b;
        Lift *L = &s_lifts[s_nlifts];
        if (de->d_name[0] == '.' || strlen(de->d_name) >= sizeof L->id) continue;
        snprintf(q, sizeof q, "%s/%s/data/models/untrack.big", s_root, de->d_name);
        if (!(b = fopen(q, "rb"))) continue;
        fclose(b);
        memset(L, 0, sizeof *L);
        snprintf(L->id, sizeof L->id, "%s", de->d_name);
        snprintf(L->label, sizeof L->label, "%s", de->d_name);
        snprintf(q, sizeof q, "%s/%s/title.txt", s_root, de->d_name);
        if ((b = fopen(q, "rb")) != NULL) {
            if (fgets(line, sizeof line, b)) {
                char *e;
                for (e = line + strlen(line); e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
                if (line[0]) snprintf(L->label, sizeof L->label, "%s", line);
            }
            fclose(b);
        }
        snprintf(q, sizeof q, "%s/%s/description.txt", s_root, de->d_name);
        s_desc[s_nlifts][0] = 0;
        if ((b = fopen(q, "rb")) != NULL) {
            char *e, *d = s_desc[s_nlifts];
            if (!fgets(d, (int)sizeof s_desc[0], b)) d[0] = 0;
            for (e = d + strlen(d); e > d && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
            fclose(b);
        }
        for (j = 0; j < 3; j++) L->bot[j] = 1e9f;          /* no station: never reached */
        s_nlifts++;
    }
    closedir(dir);
    for (i = 1; i < s_nlifts; i++)                        /* sorted by folder name */
        for (j = i; j > 0 && strcmp(s_lifts[j - 1].id, s_lifts[j].id) > 0; j--) {
            Lift t = s_lifts[j]; s_lifts[j] = s_lifts[j - 1]; s_lifts[j - 1] = t;
            char dt[sizeof s_desc[0]];
            memcpy(dt, s_desc[j], sizeof dt); memcpy(s_desc[j], s_desc[j - 1], sizeof dt); memcpy(s_desc[j - 1], dt, sizeof dt);
        }
    if (!s_nlifts) return 0;
    s_routes = 1;
    printf("AltTracks: route pack, %d routes in %s\n", s_nlifts, s_root);
    for (i = 0; i < s_nlifts; i++) printf("AltTracks:   route %s = %s\n", s_lifts[i].id, s_lifts[i].label);
    fflush(stdout);
    return 1;
}

/* packs.txt: one line per pack, "<folder><TAB><label>"; a relative folder is taken
 * from the folder of packs.txt. A pack needs data/models/untrack.big. */
static void packs_load(int picker)
{
    FILE *f;
    char line[1300], dir[1024], base[1024], *tab, *e, *sl;
    int k;
    snprintf(s_packs_root[0], sizeof s_packs_root[0], "%s", s_root);
    snprintf(s_packs_label[0], sizeof s_packs_label[0], "%s", s_pack_name);
    s_npacks = 1; s_pack_cur = 0;
    if (!picker || !(f = fopen(s_packs_file, "rb"))) return;
    snprintf(base, sizeof base, "%s", s_packs_file);
    for (k = 0; base[k]; k++) if (base[k] == '\\') base[k] = '/';
    if ((sl = strrchr(base, '/')) != NULL) *sl = 0; else base[0] = 0;
    while (fgets(line, sizeof line, f) && s_npacks < PACK_MAX) {
        FILE *b;
        char q[1100];
        for (e = line + strlen(line); e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
        if (!line[0] || line[0] == '#') continue;
        if ((tab = strchr(line, '\t')) != NULL) *tab++ = 0;
        if (line[0] == '/' || line[0] == '\\' || strstr(line, ":/") || strstr(line, ":\\"))
            snprintf(dir, sizeof dir, "%s", line);
        else
            snprintf(dir, sizeof dir, "%s%s%s", base, base[0] ? "/" : "", line);
        for (k = 0; dir[k]; k++) if (dir[k] == '\\') dir[k] = '/';
        if (ci_eq(dir, s_packs_root[0], (size_t)-1)) continue;          /* the AltTracks pack itself */
        snprintf(q, sizeof q, "%s/data/models/untrack.big", dir);
        if ((b = fopen(q, "rb")) != NULL) fclose(b);
        else {                                    /* a route pack: at least one <route>/data/models/untrack.big */
            DIR *dd = opendir(dir);
            struct dirent *de;
            int ok = 0;
            while (dd && !ok && (de = readdir(dd)) != NULL) {
                if (de->d_name[0] == '.') continue;
                snprintf(q, sizeof q, "%s/%s/data/models/untrack.big", dir, de->d_name);
                if ((b = fopen(q, "rb")) != NULL) { fclose(b); ok = 1; }
            }
            if (dd) closedir(dd);
            if (!ok) { printf("AltTracks: pack %s left out, no data/models/untrack.big in it or its folders\n", line); continue; }
        }
        snprintf(s_packs_root[s_npacks], sizeof s_packs_root[0], "%s", dir);
        if (tab && *tab) snprintf(s_packs_label[s_npacks], sizeof s_packs_label[0], "%s", tab);
        else {
            sl = strrchr(dir, '/');
            snprintf(s_packs_label[s_npacks], sizeof s_packs_label[0], "%s", sl ? sl + 1 : dir);
            s_packs_label[s_npacks][0] = (char)toupper((unsigned char)s_packs_label[s_npacks][0]);
        }
        s_npacks++;
    }
    fclose(f);
    if (s_npacks > 1) s_ride = 1;               /* the picker, even if pack 0 has no lifts */
    printf("AltTracks: %d packs in the picker (%s)\n", s_npacks, s_packs_file);
    for (k = 0; k < s_npacks; k++) printf("AltTracks:   %d %s = %s\n", k + 1, s_packs_label[k], s_packs_root[k]);
    fflush(stdout);
}

/* The mountain picked: serve that pack and load its lifts (no lifts: the normal
 * venue list, where Untracked is the pack). */
static void pack_switch(int k)
{
    int keep = s_ride;
    if (k < 0 || k >= s_npacks || k == s_pack_cur) return;
    s_pack_cur = k;
    snprintf(s_root, sizeof s_root, "%s", s_packs_root[k]);
    snprintf(s_pack_name, sizeof s_pack_name, "%s", s_packs_label[k]);
    s_nlifts = 0; s_lift[0] = 0; s_last = -1; s_inzone = -1;
    memset(s_desc, 0, sizeof s_desc);
    ride_load();
    s_ride = keep;
    printf("AltTracks: pack %s (%s), %d lifts\n", s_pack_name, s_root, s_nlifts);
    fflush(stdout);
}

static uint32_t ride_rider(void)
{
    uint32_t app = MEM32(APP_GLOBAL), lvl, race, r;
    if (app < 0x1000u || (lvl = MEM32(app + 0x72Cu)) < 0x1000u) return 0;
    if ((race = MEM32(lvl + 0x1Cu)) < 0x1000u || MEM32(race + 0x88u) == 0u) return 0;
    r = MEM32(race + 0xC4u);
    return r >= 0x1000u ? r : 0;
}

/* Rider_PlaceAt and the camera cut, called as the respawn calls them
 * (0x035660), with the vectors below the guest stack. */
static void ride_place(uint32_t rider, const Lift *L)
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp };
    uint32_t esp0 = g_esp, buf = (g_esp - 0x40u) & ~0xFu, app, lvl, cam;
    /* as the game's respawn does: a drop-in from about 1 m ([0x187C00] = 101.46,
     * physics 1 + RiderEvent 13), then the normal landing; leaving at 15 m/s */
    float c = cosf(L->heading), s = sinf(L->heading), h = 101.46f;
    int32_t view;
    MEMF(buf + 0x0u) = L->top[0]; MEMF(buf + 0x4u) = L->top[1]; MEMF(buf + 0x8u) = L->top[2]; MEMF(buf + 0xCu) = 1.0f;
    MEMF(buf + 0x10u) = c * 1500.0f; MEMF(buf + 0x14u) = s * 1500.0f; MEMF(buf + 0x18u) = 0.0f; MEMF(buf + 0x1Cu) = 0.0f;
    g_esp = buf;
    g_esp -= 4; MEM32(g_esp) = 0;                                   /* snap to the ground */
    g_esp -= 4; memcpy((void *)XBOX_PTR(g_esp), &h, 4);            /* height */
    g_esp -= 4; MEMF(g_esp) = L->heading;
    g_esp -= 4; MEM32(g_esp) = buf + 0x10u;                         /* vel */
    g_esp -= 4; MEM32(g_esp) = buf;                                 /* pos */
    g_esp -= 4; MEM32(g_esp) = 0;                                   /* return address */
    g_ecx = rider;
    sub_000344A0();
    MEM32(rider + R_PCACHE) = 0xFFFFFFFFu;
    MEM32(rider + R_LCACHE) = 0xFFFFFFFFu;
    view = (int32_t)MEM32(rider + R_VIEW);
    app = MEM32(APP_GLOBAL);
    lvl = app >= 0x1000u ? MEM32(app + 0x72Cu) : 0;
    cam = (view >= 0 && view < 4 && lvl >= 0x1000u) ? MEM32(lvl + 0xA0u + 0x80u * (uint32_t)view) : 0;
    if (cam >= 0x1000u) {
        g_esp = buf;
        g_esp -= 4; MEM32(g_esp) = 0;
        g_ecx = cam;
        sub_00078100();
    }
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
}

static void ride_tick(void)
{
    uint32_t r, phys;
    float x, y, z;
    int i, hit = -1;
    float best = s_zone_r * s_zone_r;
    if (s_builtin || MEM32(CUR_COURSE) != COURSE_UNTRACKED || MEM32(CUR_MODE) != MODE_FREERIDE || !(r = ride_rider())) {
        s_ticks = 0; s_last = -1; return;
    }
    phys = MEM32(r + R_PHYS);
    {   /* resets (crash, out of bounds, Back), for the log: where the game puts the rider */
        static int s_in_reset;
        int now = MEM32(r + R_EVENT) == 22u || phys == 4u;
        if (now != s_in_reset)
            printf("AltTracks: lift ride reset %s at (%.0f %.0f %.0f) phys %u event %u\n", now ? "starts" : "ends",
                   MEMF(r + R_POS), MEMF(r + R_POS + 4u), MEMF(r + R_POS + 8u), phys, MEM32(r + R_EVENT));
        /* the game respawns on the run of the lift picked in the venue; after a
         * lift ride, start again from the top of the last lift ridden instead */
        if (!now && s_in_reset && s_last >= 0 && (phys == 1u || phys == 2u)) {
            ride_place(r, &s_lifts[s_last]);
            printf("AltTracks: lift ride reset: back to the top of %s\n", s_lifts[s_last].id);
            fflush(stdout);
            s_inzone = -1; s_cool = 120; s_watch = 60;
        }
        if (phys == 4u && MEM32(r + R_EVENT) == 1u) s_last = -1;    /* the start gate, also after Restart: a new ride */
        s_in_reset = now;
    }
    if ((int32_t)MEM32(r + R_FINISH) >= 0 || (phys != 1u && phys != 2u) || MEM32(r + R_EVENT) == 22u) return;
    s_ticks++;
    if (s_watch && (--s_watch % 10u) == 0) {              /* the landing, for the log */
        float vx = MEMF(r + 0x180u), vy = MEMF(r + 0x184u), vz = MEMF(r + 0x188u);
        printf("AltTracks: lift ride +%2u ticks: phys %u event %u speed %.0f cm/s\n", 60u - s_watch,
               MEM32(r + R_PHYS), MEM32(r + R_EVENT), sqrtf(vx * vx + vy * vy + vz * vz));
    }
    /* tests: once, 3 s into the ride, put the rider at a given point (up a lift
     * line, facing its bottom station) so that a real arrival can be seen */
    if (s_have_approach == 1 && s_ticks == 180u) {
        s_have_approach = 2;
        printf("AltTracks: lift ride test: approach from (%.0f %.0f %.0f)\n",
               s_approach.top[0], s_approach.top[1], s_approach.top[2]);
        ride_place(r, &s_approach);
        s_cool = 30;
        return;
    }
    if (s_cool) { s_cool--; return; }
    x = MEMF(r + R_POS); y = MEMF(r + R_POS + 4u); z = MEMF(r + R_POS + 8u);
    for (i = 0; i < s_nlifts; i++) {
        float dx = x - s_lifts[i].bot[0], dy = y - s_lifts[i].bot[1], d2 = dx * dx + dy * dy;
        if (d2 < best && fabsf(z - s_lifts[i].bot[2]) < ZONE_DZ) { best = d2; hit = i; }
    }
    /* tests: XBOX_ALTTRACKS_LIFTRIDE_TEST=s -- every s seconds of riding, as if
     * the next lift's bottom station had been reached */
    if (hit < 0 && s_test_at > 0 && s_ticks % (unsigned)(s_test_at * 60) == 0)
        hit = s_test_n++ % s_nlifts;
    else if (hit >= 0 && hit == s_inzone) return;           /* still inside the zone it came from */
    s_inzone = hit;
    if (hit < 0) return;
    printf("AltTracks: lift ride %s at (%.0f %.0f %.0f) -> top (%.0f %.0f %.0f)\n", s_lifts[hit].id,
           x, y, z, s_lifts[hit].top[0], s_lifts[hit].top[1], s_lifts[hit].top[2]);
    ride_place(r, &s_lifts[hit]);
    s_last = hit;
    printf("AltTracks: lift ride placed: (%.0f %.0f %.0f) phys %u event %u\n", MEMF(r + R_POS),
           MEMF(r + R_POS + 4u), MEMF(r + R_POS + 8u), MEM32(r + R_PHYS), MEM32(r + R_EVENT));
    fflush(stdout);
    s_inzone = -1;
    s_cool = 120;                                             /* 2 s before the next station */
    s_watch = 60;
}

static void chairs_tick(void);

static void hook_alttracks_tick(void)
{
    uint32_t self = g_ecx;
    s_next_tick();
    (void)self;
    if (s_ride) ride_tick();
    if (s_chairs) chairs_tick();
}

/* ── Lift picker: Freeride's venue carousel lists the lifts ───────────
 * docs/re/notes/venue-carousel.md. The carousel always has 10 items:
 * item i shows course byte[0x1961F0+i], labelled with that course's name
 * (course table 0x1B6470, records of 0x1C, name char* at +4). In Freeride, with
 * the lift mode on, the Build hook gives item i a lift label (the 9 lifts of
 * lifts.txt, then "Whole Mtn" = the world as built): while Build runs, each
 * item's own course name points at its label, so the game lays the labels out
 * itself. After Build every item becomes course 7 (Untracked = the pack), with
 * Untracked's preview video and FE scripts, and the locks are recomputed. The
 * pick sets the lift (alttracks serves its archive when the course loads),
 * then runs the original. Any other mode: the original tables are put back
 * before Build. */
void sub_00098850(void);            /* VenueSel_Build (vt+0x2C), thiscall state */
void sub_000987A0(void);            /* VenueSel_CreateNext (vt+0x28): the pick */
void sub_000987D0(void);            /* VenueSel_UpdateLocks, thiscall state */
void sub_00099530(void);            /* VenueSel_OnResume (vt+0x38), thiscall (prev), ret 4 */
/* The game's own unlock-everything flag (its cheat), read by Progress_IsVenueAvailable
 * 0x068C30. Every lift item is course 7, and Untracked may still be locked in the
 * player's save (then all ten items are locked); the pack is not Untracked, so its
 * lifts are open: the flag is set only while the locks of the lift items are worked out. */
#define UNLOCK_ALL   0x001E13A8u
void sub_00150D70(void);            /* Arena_Alloc(name, size, flags) cdecl -> eax */

#define VENUE_MAP    0x001961F0u    /* int8 course id per item, 10 */
#define VENUE_VIDEO  0x001B8E28u    /* char* preview video per item, 10 */
#define VENUE_SCRIPT 0x001B8DD8u    /* char* FE script pair per item, 10 x 8 */
#define COURSE_TAB   0x001B6470u
#define COURSE_REC   0x1Cu
#define ARENA_TAG    0x00198100u    /* "f3stopt", a tag the FE already uses */

static int s_saved, s_skinned;
static uint32_t s_desc_buf;         /* guest copies of the descriptions, UTF-16, 256 chars per item */
static void desc_apply(uint32_t state, uint32_t item);
static uint8_t s_map0[10];
static uint32_t s_video0[10], s_script0[20];
static char s_item_lift[10][32];    /* "" = the world as built */

static uint32_t guest_call_alloc(uint32_t size)
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp, r;
    g_esp = (g_esp - 0x40u) & ~0xFu;
    g_esp -= 4; MEM32(g_esp) = 0;               /* flags */
    g_esp -= 4; MEM32(g_esp) = size;
    g_esp -= 4; MEM32(g_esp) = ARENA_TAG;
    g_esp -= 4; MEM32(g_esp) = 0;               /* return address */
    sub_00150D70();
    r = g_eax;
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
    return r;
}

static void venue_restore(void)
{
    int i;
    if (!s_saved || !s_skinned) return;
    for (i = 0; i < 10; i++) {
        MEM8(VENUE_MAP + i) = s_map0[i];
        MEM32(VENUE_VIDEO + 4u * i) = s_video0[i];
    }
    for (i = 0; i < 20; i++) MEM32(VENUE_SCRIPT + 4u * i) = s_script0[i];
    s_skinned = 0;
}

/* Racing on the pack (XBOX_ALTTRACKS_RACE=1, off by default; docs/re/notes/courses.md,
 * last section). Progress_IsVenueAvailable 0x068C30 keeps Untracked out of the race
 * and Showoff modes (2, 4, 7; 3, 5) by a mask, and it is called directly, so it can't be hooked here.
 * Instead, after the game has set the venue locks (Build, OnResume), the Untracked
 * item is opened through the item's own setter (vt+0x7C, item+0x92) while a pack is
 * the chosen mountain. The disc's Untracked (Built-in tracks) stays as it was.
 * Race times are saved as Untracked race records (0x06C9A0 is not hooked). */
static uint32_t vcall(uint32_t obj, uint32_t slot, int n, const uint32_t *args);
static int race_mode(void)          /* race 2, 4, 7; Showoff 3, 5 (the pack has untrack.sop too) */
{
    uint32_t m = MEM32(CUR_MODE);
    return m == 2u || m == 3u || m == 4u || m == 5u || m == 7u;
}

static void race_unlock(uint32_t state)
{
    uint32_t i, it, a[1];
    if (!s_race || !s_mountain || !race_mode() || state < 0x1000u) return;
    for (i = 0; i < 10u; i++) {
        if (MEM8(VENUE_MAP + i) != COURSE_UNTRACKED || (it = MEM32(state + 0x4Cu + 4u * i)) < 0x1000u) continue;
        a[0] = 1;
        vcall(it, 0x7Cu, 1, a);
        printf("AltTracks: race mode %u: Untracked (item %u) open for the pack\n", MEM32(CUR_MODE), i);
        fflush(stdout);
    }
}

static void hook_alttracks_venue_build(void)
{
    uint32_t state = g_ecx, labels, name0[10];
    int i, u = -1;
    if (!s_saved) {
        for (i = 0; i < 10; i++) { s_map0[i] = MEM8(VENUE_MAP + i); s_video0[i] = MEM32(VENUE_VIDEO + 4u * i); }
        for (i = 0; i < 20; i++) s_script0[i] = MEM32(VENUE_SCRIPT + 4u * i);
        s_saved = 1;
    }
    for (i = 0; i < 10; i++) if (s_map0[i] == COURSE_UNTRACKED) u = i;
    if (MEM32(CUR_MODE) != MODE_FREERIDE || !s_mountain || !s_nlifts || u < 0 || !(labels = guest_call_alloc(10 * 32u))) {
        venue_restore();
        g_ecx = state;
        sub_00098850();
        race_unlock(state);
        return;
    }
    venue_restore();                            /* the original ids while Build runs */
    for (i = 0; i < 10; i++) {
        const char *lab = s_routes ? "Untracked" : "Whole Mtn";
        uint32_t rec = COURSE_TAB + COURSE_REC * (uint32_t)(int8_t)s_map0[i];
        size_t k;
        s_item_lift[i][0] = 0;
        if (i < s_nlifts) {
            lab = s_lifts[i].label[0] ? s_lifts[i].label : s_lifts[i].id;
            snprintf(s_item_lift[i], sizeof s_item_lift[i], "%s", s_lifts[i].id);
        }
        for (k = 0; k < 31 && lab[k]; k++) MEM8(labels + 32u * i + k) = (uint8_t)lab[k];
        MEM8(labels + 32u * i + k) = 0;
        name0[i] = MEM32(rec + 4u);
        MEM32(rec + 4u) = labels + 32u * i;
    }
    g_ecx = state;
    sub_00098850();
    for (i = 9; i >= 0; i--)                    /* back to the courses' own names */
        MEM32(COURSE_TAB + COURSE_REC * (uint32_t)(int8_t)s_map0[i] + 4u) = name0[i];
    for (i = 0; i < 10; i++) {
        MEM8(VENUE_MAP + i) = COURSE_UNTRACKED;
        MEM32(VENUE_VIDEO + 4u * i) = s_video0[u];
        MEM32(VENUE_SCRIPT + 8u * i) = s_script0[2 * u];
        MEM32(VENUE_SCRIPT + 8u * i + 4u) = s_script0[2 * u + 1];
    }
    s_skinned = 1;
    if (!s_desc_buf) s_desc_buf = guest_call_alloc(10 * 512u);
    if (s_desc_buf)
        for (i = 0; i < 10; i++) {
            size_t k;
            const char *d = i < s_nlifts ? s_desc[i] : "";
            for (k = 0; k < 255 && d[k]; k++) MEM16(s_desc_buf + 512u * i + 2u * k) = (uint8_t)d[k];
            MEM16(s_desc_buf + 512u * i + 2u * k) = 0;
        }
    {
        uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp;
        uint8_t cheat = MEM8(UNLOCK_ALL);
        g_esp = (g_esp - 0x40u) & ~0xFu;
        g_esp -= 4; MEM32(g_esp) = 0;
        MEM8(UNLOCK_ALL) = 1;                   /* the lifts: open whatever the save has unlocked */
        g_ecx = state;
        sub_000987D0();
        MEM8(UNLOCK_ALL) = cheat;
        g_esp = esp0;
        g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
    }
    desc_apply(state, 0);
    printf("AltTracks: venue carousel lists the lifts (%d)\n", s_nlifts);
    fflush(stdout);
}


static void hook_alttracks_venue_resume(void)
{
    uint32_t state = g_ecx;
    uint8_t cheat = MEM8(UNLOCK_ALL);
    if (s_skinned) MEM8(UNLOCK_ALL) = 1;        /* it works the locks out again */
    sub_00099530();
    MEM8(UNLOCK_ALL) = cheat;
    race_unlock(state);
    desc_apply(state, 0);
}

static void hook_alttracks_venue_pick(void)
{
    uint32_t state = g_ecx, list, item, idx = 0xFFFFFFFFu;
    if (s_skinned && (list = MEM32(state + 0x34u)) >= 0x1000u && (item = MEM32(list + 0x120u)) >= 0x1000u)
        idx = MEM32(item + 4u);
    s_builtin = MEM32(CUR_MODE) == MODE_FREERIDE && !s_mountain;
    if (s_builtin) s_lift[0] = 0;
    if (!s_skinned && MEM32(CUR_MODE) != MODE_FREERIDE) {      /* other modes: the whole pack */
        snprintf(s_lift, sizeof s_lift, "%s", s_routes && s_nlifts ? s_lifts[0].id : "");
        if (s_race && s_mountain && race_mode())
            printf("AltTracks: race on %s%s%s\n", s_pack_name, s_lift[0] ? ", route " : "", s_lift);
    }
    if (!s_ride && MEM32(CUR_MODE) == MODE_FREERIDE)           /* no lift picker: the lift set, also after a race */
        snprintf(s_lift, sizeof s_lift, "%s", s_lift_set);
    if (s_skinned && idx < 10u) {
        snprintf(s_lift, sizeof s_lift, "%s", s_item_lift[idx]);
        printf("AltTracks: picked item %u, lift %s\n", idx, s_lift[0] ? s_lift : "(as built)");
        fflush(stdout);
    } else if (s_builtin) {
        printf("AltTracks: built-in tracks picked: nothing served\n");
        fflush(stdout);
    }
    served_update();
    s_last = -1; s_inzone = -1;                 /* a new ride: resets no longer return to a lift of the ride before */
    g_ecx = state;
    sub_000987A0();
}

/* ── The mountain picker: a native list screen before the venue carousel ──
 *
 * docs/re/notes/native-screens.md, sections 1.1 and 1.2. In Freeride,
 * SETUP CHARACTER's Continue (CreateNext 0x089480) would open the venue; we
 * open "SELECT MOUNTAIN" instead (Built-in tracks / the pack), and its pick
 * opens that venue. The screen is a clone of 'f3stnumply' (SELECT NUMBER OF
 * PLAYERS) with its own vtable copy inside the object: ours are the objects
 * with MEM32(s) == s + 0x4C, which a real numply object (0x4C bytes) cannot
 * be. Its Build, CreateNext and destructor slots are the numply ones, hooked
 * here with that test; the numply-specific others take the base ones. */
void sub_00089480(void);            /* CharSetup_CreateNext, thiscall -> state */
void sub_00097F90(void);            /* NumPlayers_Build */
void sub_00097F50(void);            /* NumPlayers_CreateNext */
void sub_0007BED0(void);            /* NumPlayers_dtor(flags), ret 4 */
void sub_00098620(void);            /* DiffSel_CreateNext: a fresh venue state; `this` unused */
void sub_00150DB0(void);            /* Mem_Fill(ptr, val, size) cdecl */
void sub_00085BE0(void);            /* cFEState_ctor */
void sub_00087300(void);            /* cFEState_BuildFramedList(textId, y, legend), ret 12 */
void sub_000A6840(void);            /* cFE3DWText_ctor(state, list, font), ret 12 */
void sub_00087350(void);            /* cFEState_LayoutList */

#define NUMPLY_VT    0x00196578u
#define VENUE_VT     0x00198438u
#define TAG_NUMPLY   0x00196ADCu    /* "f3stnumply" */
#define TAG_SNGLTXT  0x00198670u    /* "f3wsngltxt" */
#define TEXT_VT      0x00199BB0u    /* cFE3DWText */
#define NUMPLY_TITLE 0xDABu         /* SELECT NUMBER OF PLAYERS, relabelled */
#define FE_FLOW_FREERIDE 4u         /* [[app]+0x730]+0xE8 */
#define PK_VT     0x4Cu             /* our object: state 0x4C, vtable 0x70, then: */
#define PK_LABEL  0xBCu             /* 1 + PACK_MAX labels of 32 */
#define PK_TITLE  0x13Cu            /* 32 */
#define PK_ONES   0x15Cu            /* vec4 {1,1,1,1} */
#define PK_VENUE  0x16Cu            /* the venue state 0x089480 made, not yet handed out */
#define PK_GOLD   0x170u            /* vec4, the highlight colour the game's own lists use */
#define PK_SIZE   0x180u

static const char *mountain_name(int m)
{
    return !m ? "Built-in tracks" : m - 1 < s_npacks ? s_packs_label[m - 1] : s_pack_name;
}
static int picker_rows(void) { return 1 + (s_npacks > 1 ? s_npacks : 1); }

static uint32_t gcall(void (*fn)(void), uint32_t ecx, int n, const uint32_t *args)
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp, r;
    int i;
    g_esp = (g_esp - 0x80u) & ~0xFu;
    for (i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;               /* return address */
    g_ecx = ecx;
    fn();
    r = g_eax;
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
    return r;
}

static uint32_t vcall(uint32_t obj, uint32_t slot, int n, const uint32_t *args)
{
    void (*fn)(void) = recomp_resolve_icall(MEM32(MEM32(obj) + slot));
    return fn ? gcall(fn, obj, n, args) : 0;
}

static void put_str(uint32_t at, const char *t, size_t cap)
{
    size_t k;
    for (k = 0; k + 1 < cap && t[k]; k++) MEM8(at + k) = (uint8_t)t[k];
    MEM8(at + k) = 0;
}

/* The venue's text box [state+0x44] (cFEHelpText): the game puts the course's
 * description there (0x098A40: Untracked's, for every lift item); then the lift's
 * own, for an item that is open. The box only takes string ids (0x0A67E0): its
 * 0x0A5110 looks the id up and lays the text out in the box's layout at +0x108
 * (reset 0x0BDDB0, font 0x0BE450, rect 0x0BDDD0, text 0x0BE480). The same steps
 * with the lift's own UTF-16 text; +0x100 (the id) is left as the game set it. */
void sub_000BDDB0(void);
void sub_000BE450(void);
void sub_000BDDD0(void);
void sub_000BE480(void);
void sub_00099600(void);            /* VenueSel_OnSelChanged (vt+0x58), thiscall (old, new item), ret 8 */
void sub_000995E0(void);            /* VenueSel_RefreshText (vt+0x40), thiscall */

static void desc_apply(uint32_t state, uint32_t item)
{
    uint32_t list, box, idx, a[1];
    if (!s_skinned || !s_desc_buf || state < 0x1000u) return;
    if (item < 0x1000u && ((list = MEM32(state + 0x34u)) < 0x1000u || (item = MEM32(list + 0x120u)) < 0x1000u)) return;
    idx = MEM32(item + 4u);
    if (idx >= 10u || !MEM16(s_desc_buf + 512u * idx) || !MEM8(item + 0x92u)) return;
    if ((box = MEM32(state + 0x44u)) < 0x1000u) return;
    {
        uint32_t lay = box + 0x108u, r4[4];
        a[0] = 0;                        gcall(sub_000BDDB0, lay, 1, a);
        a[0] = MEM32(box + 0xF0u);       gcall(sub_000BE450, lay, 1, a);
        r4[0] = MEM32(box + 0x70u); r4[1] = MEM32(box + 0x74u);
        r4[2] = MEM32(box + 0xE0u); r4[3] = MEM32(box + 0xE4u);
        gcall(sub_000BDDD0, lay, 4, r4);
        a[0] = s_desc_buf + 512u * idx;  gcall(sub_000BE480, lay, 1, a);
        MEM8(box + 0xFDu) = 1;
    }
}

static void hook_alttracks_venue_selchanged(void)
{
    uint32_t state = g_ecx, item = MEM32(g_esp + 8u);
    sub_00099600();
    desc_apply(state, item);
}

static void hook_alttracks_venue_refresh(void)
{
    uint32_t state = g_ecx;
    sub_000995E0();
    desc_apply(state, 0);
}

static int picker_is(uint32_t s) { return s >= 0x1000u && MEM32(s) == s + PK_VT; }

static uint32_t picker_new(uint32_t venue)
{
    static const struct { uint32_t slot, fn; } k_slots[] = {
        { 0x34, 0x087900 },     /* type 6, as SETUP CHARACTER: the venue keeps its back style */
        { 0x38, 0x085420 },     /* OnResume: base */
        { 0x44, 0x085D50 },     /* Update: base (numply's disables item 1 with one pad) */
        { 0x4C, 0x0B5C10 },     /* on shown: stub */
        { 0x50, 0x0B5C10 },     /* on left forward: stub (numply's moves the camera) */
        { 0x58, 0x085510 },     /* OnFocus: base */
    };
    uint32_t a[3], s, i;
    a[0] = TAG_NUMPLY; a[1] = PK_SIZE; a[2] = 0;
    if (!(s = gcall(sub_00150D70, 0, 3, a))) return 0;
    a[0] = s; a[1] = 0xDEADC0DEu; a[2] = PK_SIZE;
    gcall(sub_00150DB0, 0, 3, a);
    gcall(sub_00085BE0, s, 0, 0);
    for (i = 0; i < 0x70u; i += 4) MEM32(s + PK_VT + i) = MEM32(NUMPLY_VT + i);
    for (i = 0; i < sizeof k_slots / sizeof k_slots[0]; i++) MEM32(s + PK_VT + k_slots[i].slot) = k_slots[i].fn;
    MEM32(s) = s + PK_VT;
    for (i = 0; i < (uint32_t)picker_rows(); i++) put_str(s + PK_LABEL + 32u * i, mountain_name((int)i), 32);
    put_str(s + PK_TITLE, "SELECT MOUNTAIN", 32);
    for (i = 0; i < 4; i++) MEMF(s + PK_ONES + 4u * i) = 1.0f;
    MEMF(s + PK_GOLD) = 1.0f; MEMF(s + PK_GOLD + 4u) = 0.953f;
    MEMF(s + PK_GOLD + 8u) = 0.729f; MEMF(s + PK_GOLD + 12u) = 0.106f;
    MEM32(s + PK_VENUE) = venue;
    return s;
}

/* SETUP CHARACTER's CreateNext: in Freeride, the picker instead of the venue. */
static void hook_alttracks_setup_next(void)
{
    uint32_t v, s, fe;
    sub_00089480();
    v = g_eax;
    fe = MEM32(MEM32(APP_GLOBAL) + 0x730u);
    if (!v || MEM32(v) != VENUE_VT || fe < 0x1000u || MEM32(fe + 0xE8u) != FE_FLOW_FREERIDE) return;
    if (!(s = picker_new(v))) return;
    printf("AltTracks: mountain picker before the venue\n");
    fflush(stdout);
    g_eax = s;
}

/* Build: a framed list as numply's (0x097F90 / 0x097FD0), our labels. */
static void picker_build(uint32_t s)
{
    uint32_t a[3], list, it, g, p;
    int i, n;
    a[0] = NUMPLY_TITLE; a[1] = 0x43420000u; a[2] = 0x000Au;    /* 194.0f; legend: select, back */
    MEM8(s + 0x18u) = 0;                                         /* no Options here */
    gcall(sub_00087300, s, 3, a);
    list = MEM32(s + 0x34u);
    for (i = 0; i < picker_rows(); i++) {
        a[0] = TAG_SNGLTXT; a[1] = 0x110u; a[2] = 0;
        if (!(it = gcall(sub_00150D70, 0, 3, a))) continue;
        a[0] = it; a[1] = 0xDEADC0DEu; a[2] = 0x110u;
        gcall(sub_00150DB0, 0, 3, a);
        a[0] = s; a[1] = list; a[2] = MEM32(MEM32(APP_GLOBAL) + 0x5Cu);
        gcall(sub_000A6840, it, 3, a);
        MEM32(it + 0xF8u) = MEM32(0x00197BB8u);                 /* item scale */
        a[0] = s + PK_LABEL + 32u * (uint32_t)i;
        vcall(it, 0xA8u, 1, a);                                  /* SetTextLiteral */
        a[0] = s + PK_GOLD;
        vcall(it, 0x80u, 1, a);                                  /* highlighted */
        a[0] = s + PK_ONES;
        vcall(it, 0x84u, 1, a);                                  /* not highlighted */
        vcall(it, 0x24u, 1, a);
        MEM32(it + 4u) = (uint32_t)i;
        a[0] = it;
        vcall(list, 0xA0u, 1, a);                                /* AddItem */
    }
    gcall(sub_00087350, s, 0, 0);
    MEM32(s + 0x1Cu) = 0;
    MEM8(s + 0x24u) = 1;
    a[0] = (uint32_t)s_mountain;
    vcall(list, 0xACu, 1, a);                                    /* the cursor on the last choice */
    /* the title: the frame group's text widget showing NUMPLY_TITLE */
    g = MEM32(s + 0x38u);
    for (n = 0, p = g >= 0x1000u ? MEM32(g + 0x100u) : 0; p >= 0x1000u && p != g + 0x104u && n < 32;
         n++, p = MEM32(p + 0x0Cu))
        if (MEM32(p) == TEXT_VT && MEM32(p + 0x100u) == NUMPLY_TITLE) {
            a[0] = s + PK_TITLE;
            vcall(p, 0xA8u, 1, a);
            break;
        }
    printf("AltTracks: mountain picker built (title %s)\n", p >= 0x1000u && n < 32 && p != g + 0x104u ? "set" : "not found");
    fflush(stdout);
}

static void hook_alttracks_numply_build(void)
{
    uint32_t s = g_ecx;
    if (!picker_is(s)) { sub_00097F90(); return; }
    picker_build(s);
    g_esp += 4;                                                  /* ret */
}

static void hook_alttracks_numply_next(void)
{
    uint32_t s = g_ecx, list, item, id = 1, v;
    if (!picker_is(s)) { sub_00097F50(); return; }
    if ((list = MEM32(s + 0x34u)) >= 0x1000u && (item = MEM32(list + 0x120u)) >= 0x1000u) id = MEM32(item + 4u);
    s_mountain = id < (uint32_t)picker_rows() ? (int)id : 1;
    if (s_mountain) pack_switch(s_mountain - 1);
    printf("AltTracks: mountain %s\n", mountain_name(s_mountain));
    fflush(stdout);
    v = MEM32(s + PK_VENUE);
    MEM32(s + PK_VENUE) = 0;
    if (!v) v = gcall(sub_00098620, s, 0, 0);                    /* after a Back from the venue */
    g_esp += 4;                                                  /* ret */
    g_eax = v;
}

static void hook_alttracks_numply_dtor(void)
{
    uint32_t s = g_ecx, v, a[1];
    if (picker_is(s) && (v = MEM32(s + PK_VENUE)) != 0) {       /* left with Back: the unused venue */
        MEM32(s + PK_VENUE) = 0;
        a[0] = 1;
        vcall(v, 0x00u, 1, a);
    }
    g_ecx = s;
    sub_0007BED0();
}

void (*alttracks_lookup(unsigned int xbox_va, void (*next)(void)))(void)
{
    if (xbox_va == 0x000AD4A0u && (s_ride || s_chairs)) {
        s_next_tick = next ? next : sub_000AD4A0;
        return hook_alttracks_tick;
    }
    if (s_ride || s_race) {
        if (xbox_va == 0x00098850u) return hook_alttracks_venue_build;
        if (xbox_va == 0x000987A0u) return hook_alttracks_venue_pick;
        if (xbox_va == 0x00099530u) return hook_alttracks_venue_resume;
    }
    if (!s_ride) return 0;
    if (xbox_va == 0x00099600u) return hook_alttracks_venue_selchanged;
    if (xbox_va == 0x000995E0u) return hook_alttracks_venue_refresh;
    if (xbox_va == 0x00089480u) return hook_alttracks_setup_next;
    if (xbox_va == 0x00097F90u) return hook_alttracks_numply_build;
    if (xbox_va == 0x00097F50u) return hook_alttracks_numply_next;
    if (xbox_va == 0x0007BED0u) return hook_alttracks_numply_dtor;
    return 0;
}

/* ── Moving lift chairs (XBOX_ALTTRACKS_CHAIRS=1, off by default) ──────
 * The pack's chairs are placed models (instances of 0x90 bytes), and nothing in
 * the game moves them. The instance draw 0x0F6DD0 hands each instance's own
 * matrix (+0x00, row-major, position at +0x30) to the renderer every frame and
 * does no box test per instance, so writing the matrix moves the chair. Each chair slides from its own place to
 * the next chair's place on the same cable, then all snap back together: the
 * chairs look alike, so it reads as one moving rope. The two cables of a lift
 * run in opposite directions. Only the position is written; the bbox stays
 * (collision only uses it for instances with +0x68 bit 0x20, logged at the scan).
 * A chair is the copied Snowdream chair model: record size 0x230, extents
 * 240.5 x 168.2 x 590.9 cm. XBOX_ALTTRACKS_CHAIRS_SPEED=<m/s> (default 2.5).
 * A chair the pack moves by itself (a script object of its own runs it: +0x64 set)
 * is left alone, also when that only starts during the ride. */
#define WORLD_DATA   0x001FAF90u    /* world 0x1FAF88 +8: the course .xbd at race time (ResolveInstances 0x13B320, 0x04EC8C) */
#define GUEST_TOP    0x04000000u    /* 64 MB: every pointer read here must be below it, */
#define GUEST_LOW(p) ((p) & 0x7FFFFFFFu)    /* once the 0x80000000 of the same memory's other address is off */
#define CHAIR_MAX    2048

typedef struct { uint32_t inst; float p[3], v[3]; int own; } Chair;
static Chair *s_ch;
static int s_nch;
static float s_ch_speed = 2.5f, s_ch_gap = 10000.0f, s_ch_t;

static void chairs_init(void)
{
    const char *c = getenv("XBOX_ALTTRACKS_CHAIRS"), *v = getenv("XBOX_ALTTRACKS_CHAIRS_SPEED");
    if (!c || c[0] != '1') return;
    if (!(s_ch = (Chair *)calloc(CHAIR_MAX, sizeof *s_ch))) return;
    if (v && atof(v) > 0.0 && atof(v) < 20.0) s_ch_speed = (float)atof(v);
    s_chairs = 1;
    printf("AltTracks: moving chairs on, %.1f m/s\n", s_ch_speed);
}

static int chair_model(uint32_t m)
{
    m = GUEST_LOW(m);
    return m >= 0x1000u && m < GUEST_TOP - 0x40u && MEM32(m) == 0x230u && fabsf(MEMF(m + 0x1Cu) - 240.5f) < 2.0f &&
           fabsf(MEMF(m + 0x24u) - 590.9f) < 2.0f;
}

static int float_cmp(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* Find the chairs and, for each, where it slides to: the next chair along its
 * cable, in the cable's direction (row 1 of the matrix runs along the cable,
 * row 0 across it). Which way a cable runs comes from which side of the lift
 * line it hangs on: the chair's offset from the nearest chair of the other cable. */
static void chairs_scan(uint32_t data)
{
    uint32_t n = MEM32(data + 0x14u), arr = GUEST_LOW(MEM32(data + 0x5Cu)), i;
    static float s_side[CHAIR_MAX][2], s_dir[CHAIR_MAX][2], s_len[CHAIR_MAX];
    static signed char s_sgn[CHAIR_MAX];
    static short s_next[CHAIR_MAX];
    int a, b, nlen = 0, flagged = 0, linked = 0, own = 0;
    s_nch = 0; s_ch_t = 0.0f;
    if (arr < 0x1000u || n > 200000u || arr >= GUEST_TOP || 0x90u * n > GUEST_TOP - arr) {
        printf("AltTracks: moving chairs: no instance table at %08X (+0x14 = %u, +0x5C = %08X)\n", data, n, arr);
        fflush(stdout);
        return;
    }
    for (i = 0; i < n && s_nch < CHAIR_MAX; i++) {
        uint32_t in = arr + 0x90u * i;
        float sx, sy, dx, dy, l;
        Chair *c;
        if (!chair_model(MEM32(in + 0x40u))) continue;
        if (MEM32(in + 0x64u)) { own++; continue; }
        c = &s_ch[s_nch];
        c->inst = in; c->own = 0;
        c->p[0] = MEMF(in + 0x30u); c->p[1] = MEMF(in + 0x34u); c->p[2] = MEMF(in + 0x38u);
        sx = MEMF(in + 0x00u); sy = MEMF(in + 0x04u); l = sqrtf(sx * sx + sy * sy);
        dx = -MEMF(in + 0x10u); dy = -MEMF(in + 0x14u);
        if (l < 1e-3f) continue;
        s_side[s_nch][0] = sx / l; s_side[s_nch][1] = sy / l;
        l = sqrtf(dx * dx + dy * dy);
        if (l < 1e-3f) continue;
        s_dir[s_nch][0] = dx / l; s_dir[s_nch][1] = dy / l;
        if (MEM32(in + 0x68u) & 0x20u) flagged++;
        s_nch++;
    }
    for (a = 0; a < s_nch; a++) {               /* the cable's direction: by its side of the line */
        float best = 1e30f, lat = 0.0f;
        for (b = 0; b < s_nch; b++) {
            float ex = s_ch[b].p[0] - s_ch[a].p[0], ey = s_ch[b].p[1] - s_ch[a].p[1];
            float al = fabsf(ex * s_dir[a][0] + ey * s_dir[a][1]), la = ex * s_side[a][0] + ey * s_side[a][1];
            if (b == a || al > 6000.0f || fabsf(la) < 50.0f || fabsf(la) > 800.0f || al >= best) continue;
            best = al; lat = la;
        }
        s_sgn[a] = lat > 0.0f ? -1 : 1;         /* the other cable on its +side: this one is on the -side */
    }
    for (a = 0; a < s_nch; a++) {               /* the next chair on the same cable */
        float mx = s_sgn[a] * s_dir[a][0], my = s_sgn[a] * s_dir[a][1], best = 30000.0f;
        s_next[a] = -1;
        for (b = 0; b < s_nch; b++) {
            float ex = s_ch[b].p[0] - s_ch[a].p[0], ey = s_ch[b].p[1] - s_ch[a].p[1];
            float al = ex * mx + ey * my, la = fabsf(ex * s_side[a][0] + ey * s_side[a][1]);
            if (b == a || s_sgn[b] != s_sgn[a] || al < 500.0f || al >= best || la > 150.0f + 0.05f * al) continue;
            best = al; s_next[a] = (short)b;
        }
        if (s_next[a] >= 0) {
            Chair *c = &s_ch[a], *d = &s_ch[s_next[a]];
            int k;
            for (k = 0; k < 3; k++) c->v[k] = d->p[k] - c->p[k];
            s_len[nlen++] = best;
            linked++;
        }
    }
    if (nlen) { qsort(s_len, (size_t)nlen, sizeof s_len[0], float_cmp); s_ch_gap = s_len[nlen / 2]; }
    for (a = 0; a < s_nch; a++) {               /* the last chair of a cable: on, as the one before it moved */
        int k, prev = -1;
        if (s_next[a] >= 0) continue;
        for (b = 0; b < s_nch && prev < 0; b++) if (s_next[b] == a) prev = b;
        for (k = 0; k < 3; k++) s_ch[a].v[k] = prev >= 0 ? s_ch[a].p[k] - s_ch[prev].p[k] : 0.0f;
        if (prev < 0) { s_ch[a].v[0] = s_sgn[a] * s_dir[a][0] * s_ch_gap; s_ch[a].v[1] = s_sgn[a] * s_dir[a][1] * s_ch_gap; }
    }
    printf("AltTracks: moving chairs: %d chairs of %u instances, %d linked, gap %.0f m, %d with the collision flag, %d moved by the pack\n",
           s_nch, n, linked, s_ch_gap / 100.0f, flagged, own);
    fflush(stdout);
}

static void chairs_tick(void)
{
    static uint32_t s_k1 = 1u, s_k3;          /* 1: never a real pointer, so the first race tick logs */
    uint32_t d1, a1;
    float ph;
    int i, k;
    if (s_builtin || MEM32(CUR_COURSE) != COURSE_UNTRACKED) { s_k1 = 1u; s_k3 = 0; return; }
    d1 = GUEST_LOW(MEM32(WORLD_DATA));
    a1 = d1 >= 0x1000u && d1 < GUEST_TOP - 0x60u ? GUEST_LOW(MEM32(d1 + 0x5Cu)) : 0;
    if (d1 != s_k1 || a1 != s_k3 || s_ch_load) {   /* a new course, or the same place in memory filled again */
        s_k1 = d1; s_k3 = a1; s_nch = 0; s_ch_load = 0;
        printf("AltTracks: moving chairs: course data %08X, instances %08X\n", d1, a1);
        fflush(stdout);
        if (d1 >= 0x1000u && d1 < GUEST_TOP - 0x60u) chairs_scan(d1);
    }
    if (!s_nch) return;
    s_ch_t += 1.0f / 60.0f;
    ph = fmodf(s_ch_t * s_ch_speed * 100.0f / s_ch_gap, 1.0f);
    for (i = 0; i < s_nch; i++) {
        Chair *c = &s_ch[i];
        if (c->own) continue;
        if (MEM32(c->inst + 0x64u)) {         /* the pack's own mover started: back to its place, then hands off */
            c->own = 1;
            printf("AltTracks: moving chairs: chair %d is moved by the pack\n", i);
        }
        for (k = 0; k < 3; k++) MEMF(c->inst + 0x30u + 4u * (uint32_t)k) = c->p[k] + (c->own ? 0.0f : c->v[k] * ph);
    }
}
