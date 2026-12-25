/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_audio_mix.c -- the game's sound next to a music app the player runs on
 * the phone (Spotify, YouTube Music, ...). Android phone build only (OT_PHONE).
 * Design and findings: docs/android/MUSIC-MIXING.md.
 *
 * The game's mixer. The sound manager [0x1F82F4] keeps seven volume
 * channels, 12 bytes each from +0x3ABC:
 *     0 master   1 music   2 PA (announcer)   3 character speech
 *     4 SFX      5 jukebox (menu music)        6 Uber (music under an Uber/Tricky)
 *   +0  the player's setting (the Sound options; saved with the profile)
 *   +4  setting x the channel's level (a float table at 0x1C1C58.., which
 *       each course's config resets: SFXLEVEL, MUSICLEVEL, ... /100)
 *   +8  +4 x the channel's fade (+0x3B1C + 4*ch): what the voices use
 * The setter (0x10E050) recomputes +4 and +8 from +0 and the level table; the
 * fades (0x10E280) recompute +8 from +4; the music stream takes +8 of channel
 * 1 (or 6 in an Uber/Tricky run, 0x11442F).
 *
 * What this file changes: only the level table's entries of channels 1, 5
 * and 6, and their +4/+8 right after, never +0. So the player's own settings,
 * the profile on the memory card and the Sound options screen stay as they
 * are; every later recompute by the game keeps our factor, and a course's
 * config that rewrites the table is seen (the value differs from what we
 * wrote) and taken as the game's new level.
 *
 * Read only: the player's Tricky letters (rider + 0x56A8, 6 = "TRICKY"), the
 * rider from the level (+0xA4, as hud_anchor.c finds player 1's), the race
 * state as ot_phone.c reads it.
 *
 * Settings ("SSX Tricky env.txt"):
 *   OT_MUSIC_MODE      auto (default): the game's music while no other app
 *                      plays music; while one does, the game's music fades
 *                      out and the effects, speech and announcer stay.
 *                      mine: always the latter. game: always the game's
 *                      music, and a music app is paused when the game starts.
 *                      off: none of this -- the game exactly as before (no
 *                      focus, nothing written, Java not called).
 *   OT_MUSIC_GAME_LEVEL  how much of the game's music stays under yours,
 *                      0 (default) .. 1.
 *   OT_TRICKY_MUSIC    duck (default): when you go Tricky, Android turns your
 *                      music down and the game's Tricky music plays, until
 *                      the Tricky run ends (at most OT_TRICKY_DUCK_MAX s).
 *                      pause: your music app pauses for the Tricky run and
 *                      plays again after. off: nothing happens.
 *   OT_TRICKY_DUCK_MAX seconds, default 12.
 *   OT_MUSIC_MENUS     pause (default, auto mode): your music app is paused
 *                      in the menus and while a course loads, where the
 *                      game's menu music plays, and plays again when the ride
 *                      starts. play: never paused.
 *   OT_MUSIC_BOOST_DB  how far the game's own sound (effects, speech,
 *                      announcer) may be raised in a race while your music
 *                      plays: the phone has one volume for both. 0 .. 18,
 *                      default 12; steered to a steady loudness, with a
 *                      limiter (xa2_output_hook in xboxrecomp apu_xaudio2.c).
 *                      0: the game's sound as it is.
 *   OT_MUSIC_OWN       how the game's own player is told apart in Android's
 *                      list, where every entry is anonymised: unset (default)
 *                      assumes one of the listed players is the game's;
 *                      newest takes the newest player id at the start as the
 *                      game's (AudioMix.judge). Either way the game's log
 *                      shows "[mix] players: N media playing, M the game's".
 *   OT_MIX_TEST_TRICKY for testing only: N = a pretend Tricky moment N seconds
 *                      after the start, 6 s long (the duck without a race).
 */
#if defined(__ANDROID__) && defined(OT_PHONE)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jni.h>
#include <SDL.h>
#include <SDL_system.h>

#include "ot_posix.h"
#include "recomp/recomp_types.h"
#include "ot_audio_mix.h"
#include "ot_audio_resume.h"

#define APP_GLOBAL   0x001E3C7Cu
#define SND_MGR      0x001F82F4u
#define CH_BASE(m, c) ((m) + 0x3ABCu + 12u * (uint32_t)(c))
#define CH_FADE(m, c) ((m) + 0x3B1Cu + 4u * (uint32_t)(c))
/* a guest pointer: past the low page and inside the guest RAM (140 MB in
 * this port, xbox_compact_layout.h; game objects live above 64 MB too) */
#define GUEST_OK(a)  ((a) >= 0x1000u && (a) < 0x08C00000u)

enum { MODE_AUTO, MODE_GAME, MODE_MINE, MODE_OFF };
enum { CUE_DUCK, CUE_PAUSE, CUE_OFF };
enum { CH_MUSIC = 1, CH_JUKEBOX = 5, CH_UBER = 6, NCH = 7 };

/* the level table entry of each channel (the setter's jump table, 0x10E14C) */
static const uint32_t k_level[NCH] = { 0, 0x1C1C5Cu, 0x1C1C64u, 0x1C1C60u, 0x1C1C58u, 0x1C1C68u, 0x1C1C6Cu };

/* xboxrecomp/src/apu/apu_xaudio2.h: the SDL backend's output hook */
extern void (*xa2_output_hook)(int16_t *samples, int frames, int channels);

static int   s_mode = MODE_AUTO, s_cue = CUE_DUCK;
static int   s_menus_pause = 1;          /* OT_MUSIC_MENUS: pause (1, default) or play (0) */
static int   s_own_newest = 0;           /* OT_MUSIC_OWN=newest: the game's player by its id */
static volatile int s_boost_want;        /* raise the game's output (mix_output) */
static float s_boost_max = 3.98f;        /* OT_MUSIC_BOOST_DB, default 12 dB */
static float s_keep = 0.0f;              /* OT_MUSIC_GAME_LEVEL */
static Uint32 s_duck_max = 12000;
static float s_game[NCH], s_wrote[NCH], s_now[NCH] = { 1, 1, 1, 1, 1, 1, 1 };
static int   s_known[NCH];
static Uint32 s_test_at;                 /* OT_MIX_TEST_TRICKY, ms; 0 = off */

/* ── Java: com.opentricky.phone.AudioMix ───────────────────────────── */
static jclass    s_cls;
static jmethodID s_m_state, s_m_duck, s_m_key;

static void java_init(void)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity(), loader = NULL;
    jclass acls = NULL, lcls = NULL, c = NULL;
    jmethodID get_loader, load, init;
    jstring name;
    if (!env || !act) { printf("[mix] no activity: game music only\n"); return; }
    /* this thread's class loader is the system's: ask the activity's */
    acls = (*env)->GetObjectClass(env, act);
    get_loader = (*env)->GetMethodID(env, acls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (get_loader) loader = (*env)->CallObjectMethod(env, act, get_loader);
    if (loader) {
        lcls = (*env)->GetObjectClass(env, loader);
        load = (*env)->GetMethodID(env, lcls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        name = (*env)->NewStringUTF(env, "com.opentricky.phone.AudioMix");
        if (load && name) c = (jclass)(*env)->CallObjectMethod(env, loader, load, name);
        if (name) (*env)->DeleteLocalRef(env, name);
    }
    if (!(*env)->ExceptionCheck(env) && c) {
        s_cls = (jclass)(*env)->NewGlobalRef(env, c);
        init      = (*env)->GetStaticMethodID(env, s_cls, "init", "(Landroid/app/Activity;I)V");
        s_m_state = (*env)->GetStaticMethodID(env, s_cls, "state", "()I");
        s_m_duck  = (*env)->GetStaticMethodID(env, s_cls, "duck", "(I)V");
        s_m_key   = (*env)->GetStaticMethodID(env, s_cls, "mediaKey", "(I)V");
        if (!(*env)->ExceptionCheck(env) && init)
            (*env)->CallStaticVoidMethod(env, s_cls, init, act, (jint)(s_mode | (s_own_newest ? 0x10 : 0)));
    }
    if ((*env)->ExceptionCheck(env) || !s_m_state || !s_m_duck || !s_m_key) {
        (*env)->ExceptionClear(env);
        printf("[mix] AudioMix (Java) missing: game music only\n");
        s_m_state = s_m_duck = s_m_key = NULL;
    }
    if (c) (*env)->DeleteLocalRef(env, c);
    if (lcls) (*env)->DeleteLocalRef(env, lcls);
    if (loader) (*env)->DeleteLocalRef(env, loader);
    if (acls) (*env)->DeleteLocalRef(env, acls);
    (*env)->DeleteLocalRef(env, act);
}

static int java_int(jmethodID m)
{
    JNIEnv *env;
    jint r;
    if (!s_cls || !m || !(env = (JNIEnv *)SDL_AndroidGetJNIEnv())) return 0;
    r = (*env)->CallStaticIntMethod(env, s_cls, m);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 0; }
    return (int)r;
}

static void java_void(jmethodID m, int a)
{
    JNIEnv *env;
    if (!s_cls || !m || !(env = (JNIEnv *)SDL_AndroidGetJNIEnv())) return;
    (*env)->CallStaticVoidMethod(env, s_cls, m, (jint)a);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

/* ── Settings ───────────────────────────────────────────────────────── */
static void read_settings(void)
{
    const char *e;
    if ((e = getenv("OT_MUSIC_MODE")) && *e) {
        if (!strcmp(e, "game")) s_mode = MODE_GAME;
        else if (!strcmp(e, "mine")) s_mode = MODE_MINE;
        else if (!strcmp(e, "off")) s_mode = MODE_OFF;
    }
    if ((e = getenv("OT_MUSIC_GAME_LEVEL")) && *e) {
        s_keep = (float)atof(e);
        if (s_keep > 1.0f) s_keep /= 100.0f;          /* 30 = 0.3 */
        if (s_keep < 0.0f) s_keep = 0.0f;
        if (s_keep > 1.0f) s_keep = 1.0f;
    }
    if ((e = getenv("OT_TRICKY_MUSIC")) && *e) {
        if (!strcmp(e, "pause")) s_cue = CUE_PAUSE;
        else if (!strcmp(e, "off")) s_cue = CUE_OFF;
    }
    if ((e = getenv("OT_MUSIC_MENUS")) && *e) s_menus_pause = strcmp(e, "play") != 0;
    if ((e = getenv("OT_MUSIC_OWN")) && *e) s_own_newest = !strcmp(e, "newest");
    if ((e = getenv("OT_MUSIC_BOOST_DB")) && *e) {
        float db = (float)atof(e);
        if (db < 0.0f) db = 0.0f;
        if (db > 18.0f) db = 18.0f;
        s_boost_max = powf(10.0f, db / 20.0f);
    }
    if ((e = getenv("OT_TRICKY_DUCK_MAX")) && *e && atoi(e) > 0) s_duck_max = (Uint32)atoi(e) * 1000u;
    if ((e = getenv("OT_MIX_TEST_TRICKY")) && *e && atoi(e) > 0) s_test_at = SDL_GetTicks() + (Uint32)atoi(e) * 1000u;
    printf("[mix] music: %s, the game's music under yours %.2f, Tricky: %s (at most %u s), "
           "your music in menus: %s, game raised up to %.1f dB in races\n",
           s_mode == MODE_GAME ? "game" : s_mode == MODE_MINE ? "mine" : s_mode == MODE_OFF ? "off" : "auto", s_keep,
           s_cue == CUE_DUCK ? "duck" : s_cue == CUE_PAUSE ? "pause" : "off", (unsigned)(s_duck_max / 1000u),
           s_menus_pause ? "paused" : "plays", 20.0 * log10((double)s_boost_max));
}

void ot_audio_mix_set_menus_play(int play) { s_menus_pause = !play; }
int  ot_audio_mix_menus_play(void) { return !s_menus_pause; }

/* ── The game's mixer ───────────────────────────────────────────────── */
/* Channel c's level = the game's level x f. Writes only when it changes. */
static void set_channel(uint32_t mgr, int c, float f)
{
    uint32_t lv = k_level[c], base = CH_BASE(mgr, c);
    float cur = MEMF(lv), want, v4;
    if (!s_known[c] || cur != s_wrote[c]) {         /* the game set it (start, a course's config) */
        if (!(cur >= 0.0f && cur <= 4.0f)) return;  /* not a level: leave it alone */
        if (!s_known[c] || cur != s_game[c])
            printf("[mix] channel %d: the game's level %.3f (player's setting %.3f)\n", c, cur, MEMF(base));
        s_game[c] = cur;
        s_wrote[c] = cur;
        s_known[c] = 1;
    }
    want = s_game[c] * f;
    if (want == cur) return;
    MEMF(lv) = want;
    s_wrote[c] = want;
    /* what the setter would compute now, from the player's own +0 */
    v4 = MEMF(base) * want;
    MEMF(base + 4u) = v4;
    MEMF(base + 8u) = MEMF(CH_FADE(mgr, c)) * v4;
    if (f == 0.0f || f == 1.0f || f == s_keep)       /* the ends of a fade only */
        printf("[mix] channel %d: level %.3f (x%.2f), volume now %.3f\n", c, want, f, MEMF(base + 8u));
}

/* toward the target by 1/20 a frame: a third of a second, no click */
static float ramp(float now, float to)
{
    const float step = 0.05f;
    if (now < to) return now + step < to ? now + step : to;
    return now - step > to ? now - step : to;
}

/* 1 while the player rides a course, else 0 (menus, intro shots, results).
 * Race states (RaceState_SetState 0x2CE10): 1 PreRace, 2 StartRace,
 * 3 Countdown, 4 Race, 5 EndRace, 6..10 the lessons, 11 ReplayEndRace.
 * Riding is 2..4 and the lessons, so Freeride and lift rides count too, not
 * only a race with a countdown. Each change of state is logged once. */
static int in_race(uint32_t *lvl_out)
{
    static uint32_t logged = 0xFFFFFFFFu;
    uint32_t app = MEM32(APP_GLOBAL), lvl, race, st = 0;
    int riding;
    /* the same checks as ot_phone.c read_context, which sees races: no upper bound */
    if (app >= 0x1000u && (lvl = MEM32(app + 0x72Cu)) >= 0x1000u && (race = MEM32(lvl + 0x1Cu)) >= 0x1000u)
        st = MEM32(race + 0x1Cu);
    else
        lvl = 0;
    riding = (st >= 2u && st <= 4u) || (st >= 6u && st <= 10u);
    if (lvl_out == NULL && st != logged) {
        logged = st;
        printf("[mix] game state %u: %s\n", (unsigned)st, riding ? "riding" : "not riding (menus)");
    }
    if (!riding) return 0;
    if (lvl_out) *lvl_out = lvl;
    return 1;
}

/* Player 1 in a race: the number of Tricky letters lit (0..6), else -1 */
static int tricky_letters(void)
{
    uint32_t lvl = 0, rider, n;
    if (!in_race(&lvl)) return -1;
    if (!GUEST_OK(rider = MEM32(lvl + 0xA4u))) return -1;
    n = MEM32(rider + 0x56A8u);
    return n <= 6u ? (int)n : -1;
}

/* ── The game's output next to your music (audio thread) ───────────────
 * One volume on the phone for both: while your music plays in a race, the
 * game's own sound is raised toward a steady loudness (up to s_boost_max),
 * slowly up and quickly down, with a limiter so the peaks never clip.
 * Between races, or with no music app playing, the gain glides back to 1
 * and the sound is exactly the game's. */
static float s_ms = 0.0f;                /* mean square of the game's output, slow */
static float s_gain = 1.0f, s_lim = 1.0f;

static void mix_output(int16_t *x, int frames, int ch)
{
    const float target = 0.125f;         /* -18 dBFS RMS */
    const float ceiling = 0.89f * 32767.0f;
    float sum = 0.0f, want, a, rel;
    int i, c, n = frames * ch;
    if (frames <= 0 || ch <= 0) return;
    if (!s_boost_want && s_gain == 1.0f && s_lim == 1.0f) return;   /* untouched */
    for (i = 0; i < n; i++) { float v = x[i] / 32768.0f; sum += v * v; }
    sum /= (float)n;
    a = (float)frames / (48000.0f * 1.5f);                 /* ~1.5 s average */
    if (a > 1.0f) a = 1.0f;
    s_ms += (sum - s_ms) * a;
    want = 1.0f;
    if (s_boost_want) {
        if (s_ms > 1e-5f) {                                /* above -50 dBFS: steer */
            want = target / sqrtf(s_ms);
            if (want < 1.0f) want = 1.0f;
            if (want > s_boost_max) want = s_boost_max;
        } else {
            want = s_gain;                                 /* quiet: hold, no pumping up noise */
        }
    }
    /* up over ~2 s, down over ~0.2 s */
    a = (float)frames / (48000.0f * (want > s_gain ? 2.0f : 0.2f));
    if (a > 1.0f) a = 1.0f;
    s_gain += (want - s_gain) * a;
    if (fabsf(s_gain - 1.0f) < 0.002f && !s_boost_want) s_gain = 1.0f;
    rel = 1.0f / (48000.0f * 0.15f);                       /* limiter back up over ~150 ms */
    for (i = 0; i < frames; i++) {
        float peak = 0.0f, g;
        for (c = 0; c < ch; c++) { float v = fabsf((float)x[i * ch + c]); if (v > peak) peak = v; }
        peak *= s_gain;
        /* (at gain 1 only the release: nothing can clip, and loud passages
         * would hold the limiter on after the boost has ended) */
        if (s_gain != 1.0f && peak * s_lim > ceiling) s_lim = ceiling / peak;    /* instant down */
        else s_lim += (1.0f - s_lim) * rel;
        if (s_lim > 0.9995f && s_gain == 1.0f) s_lim = 1.0f;
        g = s_gain * s_lim;
        for (c = 0; c < ch; c++) {
            float v = (float)x[i * ch + c] * g;
            x[i * ch + c] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
        }
    }
}

/* ── Every frame ────────────────────────────────────────────────────── */
void ot_audio_mix_frame(void)
{
    static int inited, others = -1, tricky, ducked, paused, last_letters = -1, last_mine = -1, out = -1;
    static int last_race = -1, menu_paused, menu_done, boost_shown = -1;
    static int seen = -1;                           /* the last answer, not yet steady ("others" is) */
    static unsigned frame;
    static Uint32 tricky_t, hold_until;
    static ot_resume resume;                        /* is the music back after our "play"? */
    static int resume_race;                         /* race or menus when that "play" went out */
    uint32_t mgr;
    int letters, mine, st, race, boost;
    float want_music, want_uber;

    if (!inited) {
        inited = 1;
        read_settings();
        if (s_mode != MODE_OFF) {
            java_init();
            if (s_boost_max > 1.0f) xa2_output_hook = mix_output;
        }
    }
    if (s_mode == MODE_OFF) return;
    race = in_race(NULL);
    if (frame++ % 15u == 0u && s_m_state) {          /* four times a second */
        static Uint32 seen_t;
        Uint32 steady;
        st = java_int(s_m_state);
        /* the same answer for a while before it counts: a player's start or
         * stop for a moment changes nothing. Music starting counts after 1 s.
         * Music stopping counts after 1 s in the menus but 6 s while riding,
         * so a music app changing tracks or buffering doesn't bring the
         * game's music up under yours for a moment. */
        if ((st & 1) != seen) { seen = st & 1; seen_t = SDL_GetTicks(); }
        steady = SDL_GetTicks() - seen_t;
        if (seen != others && steady >= (seen || !race ? 1000u : 6000u)) {
            others = seen;
            printf("[mix] another app's music: %s\n", others ? "playing" : "not playing");
            /* started again by hand after our menu pause: it is the player's
             * again, and no "play" is owed at the next ride (they may have
             * stopped it themselves by then) */
            if (others) menu_paused = 0;
        }
        if (((st >> 1) & 3) != out && ((st >> 8) & 0xFFFF)) {
            out = (st >> 1) & 3;
            printf("[mix] output: %s, latency about %d ms\n",
                   out == 2 ? "Bluetooth" : out == 1 ? "wired/USB" : "speaker", ((st >> 8) & 0xFFFF) - 1);
        }
        /* what Android lists, in the game's own log (no logcat needed): the
         * media players playing, how many are the game's, and how ours was
         * found. Once per change, at most every 2 s. */
        {
            static int shown = -1;
            static Uint32 shown_t;
            int players = ((st >> 4) & 15) | (((st >> 24) & 15) << 4) | (((st >> 28) & 3) << 8);
            if (players != shown && SDL_GetTicks() - shown_t >= 2000u) {
                static const char *const how[4] = { "assumed", "by uid", "by newest id", "?" };
                shown = players;
                shown_t = SDL_GetTicks();
                printf("[mix] players: %d media playing, %d the game's (%s)\n",
                       (st >> 4) & 15, (st >> 24) & 15, how[(st >> 28) & 3]);
            }
        }
    }
    mine = s_mode == MODE_MINE || (s_mode == MODE_AUTO && others == 1);

    /* Menus and races (auto, OT_MUSIC_MENUS=pause): your music app is paused
     * once in each stretch of menus, and the game's menu music plays there;
     * at the next race's countdown it plays again (only if we paused it).
     * Started again by hand in a menu, it is left alone until the next race.
     * "seen" too, not only "others": music the player stopped in the last
     * seconds of a ride still counts as playing in "others", and pausing it
     * here would start it again at the next ride. */
    if (race != last_race) {
        menu_done = 0;
        if (race && menu_paused) {
            java_void(s_m_key, 0);
            menu_paused = 0;
            hold_until = SDL_GetTicks() + 10000u;   /* "mine" while it starts again (a
                                                     * streaming app can take seconds) */
            ot_resume_sent(&resume, SDL_GetTicks());
            resume_race = race;
            printf("[mix] race: your music plays again\n");
        }
        last_race = race;
    }
    if (menu_paused && !s_menus_pause && !race) {   /* "play" chosen in the game's Options just now */
        java_void(s_m_key, 0);
        menu_paused = 0;
        menu_done = 0;                              /* "pause" chosen again pauses it again */
        hold_until = SDL_GetTicks() + 10000u;
        ot_resume_sent(&resume, SDL_GetTicks());
        resume_race = race;
        printf("[mix] menus: your music plays again\n");
    }
    if (s_mode == MODE_AUTO && s_menus_pause && !race && !menu_done && others == 1 && seen == 1 && !paused) {
        java_void(s_m_key, 1);
        menu_paused = 1;
        menu_done = 1;
        printf("[mix] menus: your music paused, the game's menu music on (yours plays again at the next race)\n");
    }

    /* the Tricky moment: letters going to 6 in a race, over when they drop */
    letters = tricky_letters();
    if (s_test_at) {                                /* OT_MIX_TEST_TRICKY */
        Uint32 now = SDL_GetTicks();
        letters = now >= s_test_at && now < s_test_at + 6000u ? 6 : 0;
        if (now >= s_test_at + 6000u) s_test_at = 0;
    }
    if (!tricky && letters == 6 && last_letters >= 0 && last_letters < 6) {
        tricky = 1;
        tricky_t = SDL_GetTicks();
        printf("[mix] It's Tricky\n");
        if (mine && s_cue == CUE_DUCK) { java_void(s_m_duck, 1); ducked = 1; }
        if (mine && s_cue == CUE_PAUSE && others == 1 && seen == 1) { java_void(s_m_key, 1); paused = 1; }
    } else if (tricky && (letters != 6 || SDL_GetTicks() - tricky_t > s_duck_max)) {
        tricky = 0;
        if (ducked) { java_void(s_m_duck, 0); ducked = 0; }
        if (paused) {
            java_void(s_m_key, 0);
            paused = 0;
            hold_until = SDL_GetTicks() + 10000u;
            ot_resume_sent(&resume, SDL_GetTicks());
            resume_race = race;
        }
    }
    last_letters = letters;

    /* After our "play": did the music come back? (ot_audio_resume.h) "seen"
     * is the latest answer, not yet steady, so music that starts at all, even
     * for a moment, ends the watch: it is then the player's to stop. The
     * watch lasts while the game stays where the "play" went out: the same
     * race, or the menus with "plays on" still chosen (back to "pauses",
     * a repeat would only be paused again). */
    switch (ot_resume_step(&resume, SDL_GetTicks(), seen == 1,
                           race == resume_race && (race || !s_menus_pause))) {
    case OT_RESUME_BACK:
        if (resume.repeated) printf("[mix] your music is playing again (after the second play)\n");
        break;
    case OT_RESUME_REPEAT:
        java_void(s_m_key, 0);
        hold_until = SDL_GetTicks() + 10000u;
        printf("[mix] your music did not start again within %u s: play sent once more\n", OT_RESUME_WAIT_MS / 1000u);
        break;
    case OT_RESUME_GAVE_UP:
        printf("[mix] your music still did not start: left alone (start it in your music app); "
               "the game's music comes back up in a few seconds\n");
        break;
    default:
        break;
    }

    /* our own pause holds "mine" in place: the paused app is not playing, but
     * it is the player's music, coming back after the Tricky run */
    if (paused || SDL_GetTicks() < hold_until) mine = 1;   /* and while it starts again */
    if (mine != last_mine) {
        printf("[mix] the game's music %s\n", mine ? "down (your music)" : "up");
        last_mine = mine;
    }

    want_music = mine ? s_keep : 1.0f;
    /* in a Tricky run the music stream follows the Uber channel: up while
     * your music is ducked or paused for it */
    want_uber = mine && !(tricky && (ducked || paused)) ? s_keep : 1.0f;
    if (tricky && paused) want_music = 1.0f;

    /* the game's own sound raised next to your music, in races only */
    boost = race && mine && others == 1 && !(tricky && (ducked || paused));
    s_boost_want = boost;
    if (boost != boost_shown && xa2_output_hook) {
        printf("[mix] the game's sound %s\n", boost ? "raised next to your music (with a limiter)" : "as the game makes it");
        boost_shown = boost;
    }

    s_now[CH_MUSIC]   = ramp(s_now[CH_MUSIC], want_music);
    s_now[CH_JUKEBOX] = ramp(s_now[CH_JUKEBOX], want_music);
    s_now[CH_UBER]    = ramp(s_now[CH_UBER], want_uber);

    mgr = MEM32(SND_MGR);
    if (!GUEST_OK(mgr)) return;
    set_channel(mgr, CH_MUSIC, s_now[CH_MUSIC]);
    set_channel(mgr, CH_JUKEBOX, s_now[CH_JUKEBOX]);
    set_channel(mgr, CH_UBER, s_now[CH_UBER]);
}

#endif /* __ANDROID__ && OT_PHONE */
