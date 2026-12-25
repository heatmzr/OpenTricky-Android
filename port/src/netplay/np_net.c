/*
 * np_net -- in-room multiplayer. See np_net.h (switch, limits) and
 * docs/netplay/PLAN.md (design). Ported from OpenTrickyNX np_net.c /
 * np_cmdlog.c (Windows, 127.0.0.1, 2 players): same race logic, plus a small
 * platform layer (Win32 / POSIX), LAN discovery, up to 6 players through the
 * host (star) and an optional relay (2 players).
 *
 * ── Hooks (all reached through tables, so recomp_lookup_manual sees them)
 *   0x0005BEB0  Player command (pad), thiscall, 1 arg (pointer to the 32-bit
 *               command word), ret 4. Vtable 0x189ED0 slot +0x24. After the
 *               original: our command + snapshot are sent.
 *   0x00048C40  OtherRider command (AI), same shape. Vtable 0x188D50 +0x24.
 *               For a remote player's slot the AI is NOT called: the
 *               received command is written and the stack popped like
 *               `ret 4`; then the newest snapshot is applied.
 *   0x000AC9B0  InGameState_LoadLevel (thiscall, ret; table 0x19A500),
 *               BEFORE the original: roster / track / seed sync.
 *   0x0002E040  Race_ResetPlayerRoster (thiscall, ret 8; table 0x19A580),
 *               BEFORE the original: [0x1DEC98] sync.
 *   Both command hooks are called once per rider per race tick, on the game
 *   thread (measured upstream). The network thread never writes game memory.
 *
 * ── Offsets (upstream np_cmdlog.h, MEASURED there)
 *   race = [[0x1E3C7C]+0x72C]+0x1C; race+0x18 tick, +0x1C state (3 countdown,
 *   4 race, 5 end), +0x88 rider count, +0xC4[] rider sub-object pointers.
 *   Roster 0x1DE900 stride 0x98, count [0x1DE8FC]; entry+0x7D = pad port
 *   (-1 = AI). Track [0x1DEC90], mode [0x1DEC94], seeds [0x1DEC98] /
 *   [0x1DEC9C]. RNG states 0x1FAD70 / 0x1FAD88 (6 dwords each).
 *   Rider: +0x170 pos, +0x180 vel, +0x170..+0x1BF "rec" set (pos, vel,
 *   progress, quaternion, heading), +0x454 physics mode, +0x458 RiderEvent
 *   state, +0x15C speed factor (1.0 for a Player).
 *
 * ── Players and races
 *   Player ids (pid): 0 = the host, 1..7 = guests in the order they joined
 *   (the host gives the id in WELCOME). Guests talk only to the host; the
 *   host forwards each guest's ticks to the other guests of the race.
 *   A race id is the host's load counter (header `load`). Roster slot of a
 *   pid: fixed by the host at load (setup.slot_of). Who races: the guests
 *   ready at the host's countdown (GO.active). A guest that joins while the
 *   host races waits on its loading screen for the host's next race (LATE).
 *   A player lost mid-race (no packet for XBOX_NET_TIMEOUT s, or BYE): its
 *   rider goes back to the local AI on every copy, until it is heard again.
 */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <errno.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#include <SDL.h>
#include <SDL_system.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>
#include <time.h>

#include "../recomp/recomp_types.h"
#include "np_net.h"

extern void sub_0005BEB0(void);     /* Player: command from the pad */
extern void sub_00048C40(void);     /* OtherRider: command from the AI */
extern void sub_000AC9B0(void);     /* InGameState_LoadLevel */
extern void sub_0002E040(void);     /* Race_ResetPlayerRoster */
extern void sub_00021570(void);     /* Rider_SetPhysicsModeR (thiscall rider, mode) */
extern void sub_0001E590(void);     /* Rider_SetEventState wrapper (thiscall rider, state) */
extern void sub_000384C0(void);     /* Rider_TranslateCollision (thiscall rider, &delta vec4) */
extern void sub_00035450(void);     /* Rider_RequestReset (thiscall rider, float height) */
extern void sub_000344A0(void);     /* Rider_PlaceAt (thiscall rider, pos*, vel*, heading, height, noGround), ret 20 */

int g_np_net_on = 0;

/* ── Platform layer ── */
#ifdef _WIN32
typedef SOCKET nn_sock_t;
#define NN_BADSOCK INVALID_SOCKET
static CRITICAL_SECTION s_lkx;
static void nn_lock_init(void) { InitializeCriticalSection(&s_lkx); }
static void nn_lock(void)   { EnterCriticalSection(&s_lkx); }
static void nn_unlock(void) { LeaveCriticalSection(&s_lkx); }
static void nn_sleep1(void) { Sleep(1); }
static void nn_yield(void)  { Sleep(0); }
static void nn_sock_close(nn_sock_t s) { closesocket(s); }
static int  nn_sock_err(void) { return WSAGetLastError(); }
static double nn_now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}
static DWORD WINAPI nn_thread_w(LPVOID u);
static int nn_thread_start(void) { return CreateThread(NULL, 0, nn_thread_w, NULL, 0, NULL) != NULL; }
#else
typedef int nn_sock_t;
#define NN_BADSOCK (-1)
static pthread_mutex_t s_lkx = PTHREAD_MUTEX_INITIALIZER;
static void nn_lock_init(void) {}
static void nn_lock(void)   { pthread_mutex_lock(&s_lkx); }
static void nn_unlock(void) { pthread_mutex_unlock(&s_lkx); }
static void nn_sleep1(void) { usleep(1000); }
static void nn_yield(void)  { sched_yield(); }
static void nn_sock_close(nn_sock_t s) { close(s); }
static int  nn_sock_err(void) { return errno; }
static double nn_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}
static void *nn_thread_p(void *u);
static int nn_thread_start(void)
{
    pthread_t t;
    if (pthread_create(&t, NULL, nn_thread_p, NULL)) return 0;
    pthread_detach(t);
    return 1;
}
#endif

/* ── Android: Wi-Fi multicast lock ──
 * Many phones and the Quest drop broadcast packets addressed to them unless
 * an app holds a WifiManager.MulticastLock (and the manifest asks for
 * CHANGE_WIFI_MULTICAST_STATE). Only a host needs it (it must hear the
 * guests' DISCOVER); guests get the host's OFFER as a direct packet. Pure
 * JNI on framework classes: no Java file to add. Without the permission
 * acquire() throws; we log it and carry on (guests then type the host's IP:
 * XBOX_NET=join:IP). */
#ifdef __ANDROID__
static jobject s_mlock;     /* global ref, NULL when not held */

static int nn_jni_failed(JNIEnv *env, const char *what)
{
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        fprintf(stderr, "[NET] multicast lock: %s failed (permission CHANGE_WIFI_MULTICAST_STATE?)\n", what);
        return 1;
    }
    return 0;
}

static void nn_mlock_acquire(void)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act, app = NULL, wifi = NULL, lock = NULL;
    jclass ccls = NULL, wcls = NULL, lcls = NULL;
    jstring name = NULL, tag = NULL;
    jmethodID m;
    if (s_mlock || !env || !(act = (jobject)SDL_AndroidGetActivity())) return;
    if (!(ccls = (*env)->FindClass(env, "android/content/Context")) || nn_jni_failed(env, "Context")) goto out;
    m = (*env)->GetMethodID(env, ccls, "getApplicationContext", "()Landroid/content/Context;");
    if (!m || nn_jni_failed(env, "getApplicationContext")) goto out;
    app = (*env)->CallObjectMethod(env, act, m);
    if (!app || nn_jni_failed(env, "getApplicationContext()")) goto out;
    m = (*env)->GetMethodID(env, ccls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
    name = (*env)->NewStringUTF(env, "wifi");                   /* Context.WIFI_SERVICE */
    if (!m || !name || nn_jni_failed(env, "getSystemService")) goto out;
    wifi = (*env)->CallObjectMethod(env, app, m, name);
    if (!wifi || nn_jni_failed(env, "getSystemService(wifi)")) goto out;
    if (!(wcls = (*env)->FindClass(env, "android/net/wifi/WifiManager")) || nn_jni_failed(env, "WifiManager")) goto out;
    m = (*env)->GetMethodID(env, wcls, "createMulticastLock",
                            "(Ljava/lang/String;)Landroid/net/wifi/WifiManager$MulticastLock;");
    tag = (*env)->NewStringUTF(env, "ssx-netplay");
    if (!m || !tag || nn_jni_failed(env, "createMulticastLock")) goto out;
    lock = (*env)->CallObjectMethod(env, wifi, m, tag);
    if (!lock || nn_jni_failed(env, "createMulticastLock()")) goto out;
    lcls = (*env)->GetObjectClass(env, lock);
    m = (*env)->GetMethodID(env, lcls, "setReferenceCounted", "(Z)V");
    if (!m || nn_jni_failed(env, "setReferenceCounted")) goto out;
    (*env)->CallVoidMethod(env, lock, m, JNI_FALSE);
    m = (*env)->GetMethodID(env, lcls, "acquire", "()V");
    if (!m || nn_jni_failed(env, "acquire")) goto out;
    (*env)->CallVoidMethod(env, lock, m);
    if (nn_jni_failed(env, "acquire()")) goto out;
    s_mlock = (*env)->NewGlobalRef(env, lock);
    fprintf(stderr, "[NET] Wi-Fi multicast lock held (host: hears LAN discovery)\n");
out:
    if (lcls) (*env)->DeleteLocalRef(env, lcls);
    if (lock) (*env)->DeleteLocalRef(env, lock);
    if (tag)  (*env)->DeleteLocalRef(env, tag);
    if (wcls) (*env)->DeleteLocalRef(env, wcls);
    if (wifi) (*env)->DeleteLocalRef(env, wifi);
    if (name) (*env)->DeleteLocalRef(env, name);
    if (app)  (*env)->DeleteLocalRef(env, app);
    if (ccls) (*env)->DeleteLocalRef(env, ccls);
    (*env)->DeleteLocalRef(env, act);
}

static void nn_mlock_release(void)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jclass lcls;
    jmethodID m;
    if (!s_mlock || !env) return;
    lcls = (*env)->GetObjectClass(env, s_mlock);
    m = lcls ? (*env)->GetMethodID(env, lcls, "release", "()V") : NULL;
    if (m) (*env)->CallVoidMethod(env, s_mlock, m);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (lcls) (*env)->DeleteLocalRef(env, lcls);
    (*env)->DeleteGlobalRef(env, s_mlock);
    s_mlock = NULL;
}
#else
static void nn_mlock_acquire(void) {}
static void nn_mlock_release(void) {}
#endif

/* ── Protocol ── */
#define NN_MAGIC      0x324E504Eu   /* "NPN2" (upstream "NPNT" is not compatible) */
#define NN_PROTO      4u            /* bumped on any incompatible change (2: players, 3: settings, 4: more) */
/* The game's own version, compared like a setting: raise it whenever the simulation
 * changes (maths, translated code). Copies from before 0.1.12 declare nothing, which
 * counts as 0, so they and this one refuse each other and log why. */
#define NN_GAME_VERSION 112u
#define NN_PORT       45210
#define NN_ROSTER_VA  0x001DE900u
#define NN_ROSTER_N   0x001DE8FCu
#define NN_STRIDE     0x98u
#define NN_LOOK       0x7Du         /* desc +0x00..+0x7C: name, character, outfit, board (not the pad port +0x7D) */
#define NN_RNG_A_VA   0x001FAD70u
#define NN_RNG_B_VA   0x001FAD88u
#define NN_MAXR       16u           /* entries in the SETUP packet */
#define NN_RIDERS     6u            /* entries in the game's own list: other data follows it */
#define NN_MAXP       8u            /* player ids; a race has at most 6 riders */
#define NN_RING       4096u         /* received commands, per tick */
#define NN_SNAPS      64u           /* received snapshots */
#define NN_SNAP_SZ    88u           /* +0x170..+0x1BF (0x50) + +0x454 (8) */
#define NN_NCMD       8u            /* commands repeated per packet */
#define NN_NOPID      0xFFu

enum { T_HELLO = 1, T_WELCOME, T_REQ_SETUP, T_SETUP, T_REQ_SEED, T_SEED, T_REQ_GO, T_GO, T_TICK, T_HB, T_BYE,
       T_NOGO, T_END, T_AT4, T_AT4_ACK, T_DISCOVER, T_OFFER, T_LATE, T_REFUSE };

#pragma pack(push, 1)
/* pid: the player the packet is about (sender; the original sender of a
 * packet the host forwards; the guest's new id in WELCOME). */
typedef struct { uint32_t magic; uint8_t type, proto; uint16_t load; uint8_t pid, pad[3]; } nn_hdr;
/* Settings that change the race for everyone: they must match on every copy
 * (docs/re/notes/physics-ai.md). mem[]: game constants read at load (speed
 * caps, gravity, AI tables), so a patch made by any feature is seen; e[]:
 * what features declare with np_net_setting() (player assists too: fair
 * play). */
#define NN_NMEM 21u
#define NN_NSET 16u
typedef struct { char name[20]; uint32_t value; } nn_set_ent;
typedef struct { uint32_t mem_ok, n; uint32_t mem[NN_NMEM]; nn_set_ent e[NN_NSET]; } nn_settings;
typedef struct { nn_hdr h; nn_settings set; } nn_hello;            /* HELLO, REFUSE */
/* REQ_SETUP from a guest with XBOX_NET_OWN=1: its own rider's descriptor
 * bytes, which the host writes into that guest's slot (a plain REQ_SETUP is
 * just the header). */
typedef struct { nn_hdr h; uint8_t look[NN_LOOK]; uint8_t pad[3]; } nn_req_look;
typedef struct {
    nn_hdr   h;
    uint32_t track, mode, seed9c, nroster, human;
    uint32_t diff;              /* [0x1DECAC] AI difficulty (Single Event) */
    uint32_t diff_wc;           /* [0x1DECA4] AI tier (low 16) and event (high 16), World Circuit */
    nn_settings set;
    uint32_t slot_of[NN_MAXP];  /* roster index of each pid, NN_UNSET = none */
    uint8_t  roster[NN_MAXR * NN_STRIDE];
} nn_setup;
typedef struct { nn_hdr h; uint32_t seq, seed98; } nn_seed;
typedef struct { nn_hdr h; uint32_t rng_a[6], rng_b[6], active; } nn_go;   /* active: bit per pid */
typedef struct { nn_hdr h; uint32_t alive; } nn_hb;                          /* host -> guests */
typedef struct {
    nn_hdr   h;
    int32_t  k;
    uint8_t  state, has_snap; uint16_t pad;
    uint32_t cmd[NN_NCMD];      /* cmd[i] = command of tick k - i */
    int32_t  snap_k;
    uint8_t  snap[NN_SNAP_SZ];
} nn_tick;
/* Relay registration (port/tools/np_relay.py); never forwarded. */
typedef struct { uint32_t magic; uint8_t role, pad[3]; char room[24]; } nn_reg;
#pragma pack(pop)
#define NN_TICK_NOSNAP ((int)offsetof(nn_tick, snap_k))
#define NN_REG_MAGIC   0x59525049u  /* "IPRY" */
#define NN_BIT(p)      (1u << (p))

/* ── Configuration ── */
static struct {
    int      host;
    int      discover;          /* guest: find the host by broadcast */
    int      relay;             /* both: everything goes through the relay (2 players) */
    struct sockaddr_in relay_addr;
    char     room[24];
    int32_t  test_reset[8]; /* XBOX_NET_TEST_RESET=t1,t2..: own rider resets at these ticks (test) */
    int      n_test_reset;
    int      port;
    uint32_t slot_req;          /* XBOX_NET_SLOT (host): first guest's slot */
    uint32_t period;            /* ticks between two snapshots */
    double   timeout_ms, wait_ms;
    int32_t  extrap;
    int      raw_state;     /* XBOX_NET_RAWSTATE=1: write mode / event raw (old way) */
    int32_t  pace;              /* max lead (ticks) over the others, 0 = off */
    uint32_t track_req;         /* host, test: XBOX_NET_TRACK */
    uint32_t max_players;       /* XBOX_NET_PLAYERS (host) */
    int      own;               /* XBOX_NET_OWN=1 (guest): ride my own character, outfit and board */
    int      test_pos;          /* XBOX_NET_TEST_POS=1: every rider's position every 10 s (compare copies) */
} s_cfg;
#define NN_UNSET 0xFFFFFFFFu

/* ── Network state (lock for all of it) ── */
typedef struct {
    /* the link: host side = one guest; guest side = [0] is the host */
    struct sockaddr_in addr;
    int      used, connected, bye;
    double   last_rx_ms;
    int      ready_load, nogo_load, joined_load;  /* host: this guest's race steps */
    /* this player's race data (any side) */
    int      at4_load, end_load;
    int      tick_load;
    int32_t  latest_k;
    int32_t  ck[NN_RING]; uint32_t cv[NN_RING];
    int32_t  sk[NN_SNAPS]; uint8_t sv[NN_SNAPS][NN_SNAP_SZ];
    uint8_t  look[NN_LOOK]; int look_ok;  /* host: this guest's own rider (XBOX_NET_OWN) */
} nn_peer;

static nn_sock_t s_sock = NN_BADSOCK;
/* The network thread stops when s_quit is set (the menu turning netplay off
 * or switching Host / Join); s_thread_live is 1 while it runs. */
static volatile int s_quit, s_thread_live;
static struct {
    nn_peer  p[NN_MAXP];
    int      my_pid;                      /* guest: from WELCOME, -1 before */
    int      ever;                        /* guest: was connected once */
    int      refused;                     /* guest: the host refused my settings */
    int      differ;                      /* both: the last join was refused (np_net_refused) */
    uint32_t alive;                       /* guest: host's view (HB) */
    nn_setup setup;   int setup_load;     /* host: published, -1 = none */
    nn_seed  seed;    int seed_seq;
    nn_go    go;      int go_load;
    int      my_at4_load;
    nn_setup r_setup; int r_setup_load;   /* guest: received */
    int      late_load;                   /* guest: host races `late_load` without me */
    nn_seed  r_seed;  int r_seed_seq;
    nn_go    r_go;    int r_go_load;
    unsigned long long tx_pk, tx_b, rx_pk, rx_b, rx_bad, fwd_pk;
} s_n;

/* ── Race (game thread only) ── */
typedef struct {
    int      lost;
    int32_t  last_snap_k;
    uint32_t held_cmd;
    unsigned long long n_exact, n_held, n_snap, n_extrap, n_ai, n_lost;
    double   err_sum; unsigned long long err_n; float err_max;
    int      n_big;         /* big corrections logged this race */
    unsigned long long n_bad, n_blow;   /* snapshots rejected, this copy's blow-ups */
    struct {                /* the last ticks, logged on a blow-up */
        int32_t  k, best;
        float    here[3], put[3], vhere;
        uint32_t mode, ev, smode, sev;
    } h[8];
    uint32_t h_n;
    float    sph_max;       /* largest sphere offset from R+0x170 seen, cm */
    int32_t  fade_k;        /* tick this copy's reset fade (22) began, 0 = none */
    int      own22;         /* the owner's snapshot showed 22 during that fade */
    unsigned long long n_reset, n_place; /* resets started here, placed at the owner's respawn */
} nn_remote;
static struct {
    uint32_t race;
    int      load, seed_seq, solo, last_race;
    uint32_t human;             /* index of the local human */
    uint32_t slot_of[NN_MAXP];  /* roster index of each pid (this race) */
    uint32_t remote;            /* bit per pid driven from the network */
    int      my_pid;
    nn_remote rp[NN_MAXP];
    int      barrier_done;
    uint32_t rf0;               /* race+0x18 at the barrier */
    uint32_t mycmd[NN_RING];
    uint32_t last_ev;
    double   t_barrier;
    unsigned long long n_sent_snap;
    uint32_t paced_rf, last_rf;
    unsigned long long n_pace_wait, n_pace_giveup, n_pace_susp; double pace_ms;
    int      pace_off, pace_fail_run, go4_done;
    int32_t  pace_susp_k;
} s_r;

static uint32_t nn_race_ptr(void)
{
    uint32_t app = MEM32(0x001E3C7Cu), lvl;
    if (app < 0x1000u || (lvl = MEM32(app + 0x72Cu)) < 0x1000u) return 0;
    return MEM32(lvl + 0x1Cu);
}

/* ── Settings handshake ──
 * s_set: this copy's settings (lock: s_n's lock once on; before that the
 * game thread alone). Game constants (physics-ai.md 1.3 "Global speed
 * multiplier" / "AI difficulty scale"): single dwords, and a checksum for
 * each table. */
static const struct { const char *name; uint32_t va, len; } k_mem[NN_NMEM] = {
    { "speed cap 105",   0x00187C04u, 4 }, { "speed cap 110", 0x00187C08u, 4 },
    { "speed cap boost", 0x00187C14u, 4 }, { "speed cap top", 0x00187C18u, 4 },
    { "air cap",         0x00188944u, 4 }, { "air decay",     0x001887FCu, 4 },
    { "gravity up",      0x00188938u, 4 }, { "gravity down",  0x0018893Cu, 4 },
    { "AI factor min",   0x00188CB4u, 4 }, { "AI factor max", 0x00188CB8u, 4 },
    { "AI skill tables", 0x00188CD4u, 0x58 }, { "AI weights",  0x00187AE0u, 0x58 },
    { "AI limit tables", 0x00187A40u, 0x6C },
    /* physics-ai.md 7-8: the rest of what a mod may scale */
    { "AI gains",        0x00188CACu, 8 },    { "AI approach",   0x00187BE4u, 4 },
    { "AI knockdown",    0x00187A3Cu, 4 },    { "AI course tbl", 0x00187AACu, 0x34 },
    { "player catch-up", 0x00189EB8u, 8 },    { "air drag",      0x00188940u, 4 },
    { "landing angle",   0x00188928u, 0x10 }, { "boost rates",   0x00187B64u, 0x14 },
};
static nn_settings s_set;

static void nn_settings_capture(void)       /* game thread, at load */
{
    uint32_t i, j, v[NN_NMEM];
    {   /* test: XBOX_NET_TEST_MEM=va:float changes one game constant on this
         * copy (e.g. 0x187C04:5000, a speed cap), to check that a copy whose
         * constants differ is refused cleanly */
        const char *t = getenv("XBOX_NET_TEST_MEM");
        uint32_t va;
        float f;
        if (t && *t && sscanf(t, "%x:%f", &va, &f) == 2 && va >= 0x1000u) {
            for (i = 0; i < NN_NMEM; i++)
                if (va >= k_mem[i].va && va + 4u <= k_mem[i].va + k_mem[i].len) break;
            if (i < NN_NMEM) {
                fprintf(stderr, "[NET] test: [0x%X] (%s) %g -> %g\n", va, k_mem[i].name, MEMF(va), f);
                MEMF(va) = f;
            } else {
                fprintf(stderr, "[NET] test: 0x%X is not a checked constant: ignored\n", va);
            }
        }
    }
    for (i = 0; i < NN_NMEM; i++) {
        if (k_mem[i].len == 4) { v[i] = MEM32(k_mem[i].va); continue; }
        v[i] = 2166136261u;                 /* FNV-1a over the table */
        for (j = 0; j < k_mem[i].len; j++) v[i] = (v[i] ^ MEM8(k_mem[i].va + j)) * 16777619u;
    }
    if (g_np_net_on) nn_lock();
    memcpy(s_set.mem, v, sizeof v);
    s_set.mem_ok = 1;
    if (g_np_net_on) nn_unlock();
}

void np_net_setting(const char *name, uint32_t value)
{
    uint32_t i;
    if (!name || !*name) return;
    if (g_np_net_on) nn_lock();
    for (i = 0; i < s_set.n; i++)
        if (!strncmp(s_set.e[i].name, name, sizeof s_set.e[i].name - 1)) break;
    if (i < NN_NSET) {
        if (i == s_set.n) {
            s_set.n++;
            snprintf(s_set.e[i].name, sizeof s_set.e[i].name, "%s", name);
        }
        s_set.e[i].value = value;
    }
    if (g_np_net_on) nn_unlock();
}

/* 0 when a and b agree; else 1 and the first difference in why[]. A setting
 * declared on one side only counts as different unless its value is 0 (off). */
static int nn_settings_differ(const nn_settings *a, const nn_settings *b, char *why, size_t wn)
{
    uint32_t i, j;
    if (a->mem_ok && b->mem_ok)
        for (i = 0; i < NN_NMEM; i++)
            if (a->mem[i] != b->mem[i]) {
                snprintf(why, wn, "%s (0x%08X here, 0x%08X there)", k_mem[i].name, a->mem[i], b->mem[i]);
                return 1;
            }
    for (i = 0; i < a->n && i < NN_NSET; i++) {
        uint32_t bv = 0;
        for (j = 0; j < b->n && j < NN_NSET; j++)
            if (!strncmp(a->e[i].name, b->e[j].name, sizeof a->e[i].name)) { bv = b->e[j].value; break; }
        if (a->e[i].value != bv) {
            snprintf(why, wn, "%.19s = %u here, %u there", a->e[i].name, a->e[i].value, bv);
            return 1;
        }
    }
    for (j = 0; j < b->n && j < NN_NSET; j++) {
        int found = 0;
        for (i = 0; i < a->n && i < NN_NSET; i++)
            if (!strncmp(a->e[i].name, b->e[j].name, sizeof a->e[i].name)) found = 1;
        if (!found && b->e[j].value) {
            snprintf(why, wn, "%.19s = 0 here, %u there", b->e[j].name, b->e[j].value);
            return 1;
        }
    }
    return 0;
}

static void nn_sendto(const void *p, int len, const struct sockaddr_in *to)
{
    if (s_sock == NN_BADSOCK) return;
    if (sendto(s_sock, (const char *)p, len, 0, (const struct sockaddr *)to, sizeof *to) == len) {
        nn_lock(); s_n.tx_pk++; s_n.tx_b += (unsigned)len; nn_unlock();
    }
}

static void nn_hdr_set(nn_hdr *h, int type, int load)
{
    memset(h, 0, sizeof *h);
    h->magic = NN_MAGIC; h->type = (uint8_t)type; h->proto = (uint8_t)NN_PROTO; h->load = (uint16_t)load;
    h->pid = (uint8_t)(s_cfg.host ? 0 : (s_n.my_pid >= 0 ? s_n.my_pid : NN_NOPID));
}

static int nn_same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_port == b->sin_port && a->sin_addr.s_addr == b->sin_addr.s_addr;
}

/* Lock held. Host: is guest `pid` alive? Guest: is player `pid` alive
 * (pid 0 = the host; another guest = in the host's last HB, and the host
 * alive)? */
static int nn_alive_locked(uint32_t pid)
{
    double now = nn_now_ms();
    const nn_peer *h;
    if (pid >= NN_MAXP) return 0;
    if (s_cfg.host) {
        const nn_peer *g = &s_n.p[pid];
        return pid && g->used && g->connected && !g->bye && now - g->last_rx_ms < s_cfg.timeout_ms;
    }
    h = &s_n.p[0];
    if (!h->used || !h->connected || h->bye || now - h->last_rx_ms >= s_cfg.timeout_ms) return 0;
    return pid == 0 || ((s_n.alive & NN_BIT(pid)) && !s_n.p[pid].bye);
}

static uint32_t nn_alive_mask_locked(void)
{
    uint32_t m = s_cfg.host ? 1u : 0u, i;
    for (i = 0; i < NN_MAXP; i++) if (nn_alive_locked(i)) m |= NN_BIT(i);
    return m;
}

/* Collects addresses (lock held): host -> the guests in `mask` that are
 * used; guest -> the host. */
static int nn_targets_locked(uint32_t mask, struct sockaddr_in *out)
{
    int n = 0;
    uint32_t i;
    if (!s_cfg.host) {
        if (s_n.p[0].used) out[n++] = s_n.p[0].addr;
        return n;
    }
    for (i = 1; i < NN_MAXP; i++)
        if ((mask & NN_BIT(i)) && s_n.p[i].used) out[n++] = s_n.p[i].addr;
    return n;
}

/* Guest: to the host. Host: to the guests in `mask`. */
static void nn_send_to(uint32_t mask, const void *p, int len)
{
    struct sockaddr_in to[NN_MAXP];
    int n, i;
    nn_lock(); n = nn_targets_locked(mask, to); nn_unlock();
    for (i = 0; i < n; i++) nn_sendto(p, len, &to[i]);
}

/* the players of this race other than me (host: its guests; guest: the host) */
static uint32_t nn_race_mask(void) { return s_cfg.host ? s_r.remote : 1u; }
static void nn_send(const void *p, int len) { nn_send_to(nn_race_mask(), p, len); }

static void nn_send_small(int type, int load)
{
    nn_hdr h;
    nn_hdr_set(&h, type, load);
    nn_send(&h, sizeof h);
}

static void nn_peer_reset_race(nn_peer *g)
{
    uint32_t i;
    g->ready_load = g->nogo_load = g->joined_load = g->at4_load = g->end_load = -1;
    g->tick_load = -1;
    g->latest_k = -1;
    for (i = 0; i < NN_RING; i++) g->ck[i] = -1;
    for (i = 0; i < NN_SNAPS; i++) g->sk[i] = -1;
}

/* host: pid of a known guest address, or a new id for a HELLO (-1: none) */
static int nn_host_pid_locked(const struct sockaddr_in *from, int type)
{
    uint32_t i;
    if (s_cfg.relay) {
        /* through the relay every guest has its address: 2 players */
        if (!nn_same_addr(from, &s_cfg.relay_addr)) return -1;
        if (!s_n.p[1].used) { s_n.p[1].used = 1; s_n.p[1].addr = *from; }
        return 1;
    }
    for (i = 1; i < NN_MAXP; i++)
        if (s_n.p[i].used && nn_same_addr(from, &s_n.p[i].addr)) return (int)i;
    if (type != T_HELLO) return -1;
    for (i = 1; i < NN_MAXP && i < s_cfg.max_players; i++)
        if (!s_n.p[i].used || !nn_alive_locked(i)) {
            nn_peer *g = &s_n.p[i];
            int keep_active = s_n.go_load >= 0 && (s_n.go.active & NN_BIT(i));
            if (keep_active && g->used && g->last_rx_ms > 0 && nn_now_ms() - g->last_rx_ms < 4.0 * s_cfg.timeout_ms)
                continue;       /* just lost in the current race: keep its id a little */
            memset(&g->addr, 0, sizeof g->addr);
            g->addr = *from; g->used = 1; g->connected = 0; g->bye = 0; g->last_rx_ms = 0;
            g->look_ok = 0;                 /* a new player in this place */
            nn_peer_reset_race(g);
            return (int)i;
        }
    {
        static int warned;
        if (!warned++) fprintf(stderr, "[NET] a player from %s: the room is full (%u players)\n",
                               inet_ntoa(from->sin_addr), s_cfg.max_players);
    }
    return -1;
}

static void nn_store_tick(nn_peer *g, const nn_tick *t, int len)
{
    uint32_t i;
    if (t->h.load != (uint16_t)g->tick_load) {
        for (i = 0; i < NN_RING; i++) g->ck[i] = -1;
        for (i = 0; i < NN_SNAPS; i++) g->sk[i] = -1;
        g->latest_k = -1;
        g->tick_load = t->h.load;
    }
    for (i = 0; i < NN_NCMD; i++) {
        int32_t k = t->k - (int32_t)i;
        if (k < 0) break;
        g->ck[k & (NN_RING - 1)] = k;
        g->cv[k & (NN_RING - 1)] = t->cmd[i];
    }
    if (t->k > g->latest_k) g->latest_k = t->k;
    if (t->has_snap && len == (int)sizeof(nn_tick) && t->snap_k >= 0) {
        uint32_t at = (uint32_t)t->snap_k % NN_SNAPS;
        g->sk[at] = t->snap_k;
        memcpy(g->sv[at], t->snap, NN_SNAP_SZ);
    }
}

/* Host: a guest's own rider (XBOX_NET_OWN) comes from the network, and the game
 * uses these numbers as table positions without any check: past the end it takes
 * another file's name, or no valid pointer at all. The first one out of range,
 * or NULL. The limits are the tables' last entries (13 body and head models, 87
 * suits, 14 head textures, 147 boards; the cheat riders are the last of each). */
static const char *nn_look_bad(const uint8_t *look, uint32_t *val)
{
    static const struct { uint8_t off, max; const char *name; } k[] = {
        { 0x50, 11, "character" }, { 0x54, 11, "model" }, { 0x5C, 2, "board type" }, { 0x60, 146, "board" },
        { 0x64, 86, "outfit" }, { 0x68, 12, "body" }, { 0x6C, 13, "head texture" }, { 0x70, 12, "head" },
    };
    uint32_t i, ch;
    float scale;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        memcpy(val, look + k[i].off, 4);
        if (*val > k[i].max) return k[i].name;
    }
    memcpy(&ch, look + 0x50, 4);
    memcpy(val, look + 0x74, 4);
    if (*val != ch) return "trick set";             /* the character id again, for every rider */
    if ((*val = look[0x58]) > 1u) return "stance";
    if ((*val = look[0x7C]) > 12u) return "voice";
    memcpy(val, look + 0x78, 4); memcpy(&scale, val, 4);
    if (!(scale >= 0.5f && scale <= 1.5f)) return "size";      /* NaN too; the game has 0.7 to 1.0 */
    return NULL;
}

/* The name: 9 characters at +0x04, the stats follow at +0x0E. */
static void nn_end_name(uint8_t *desc)
{
    uint32_t j;
    desc[0x0D] = 0;
    for (j = 0x04; j < 0x0D && desc[j]; j++) if (desc[j] < 0x20 || desc[j] > 0x7E) desc[j] = ' ';
}

/* Guest: the host's whole SETUP, before any of it is used: what is wrong with
 * it, or NULL. *val: the value, *at: the rider it is about (NN_UNSET: none).
 * The AI difficulty and the seeds need no check: the game compares or mixes
 * them, any value is safe. */
static const char *nn_setup_bad(const nn_setup *s, uint32_t pid, uint32_t *val, uint32_t *at)
{
    uint32_t i, j;
    const char *bad;
    *at = NN_UNSET;
    if ((*val = s->track) > 11u) return "track";
    if ((*val = s->mode) < 1u || *val > 7u || *val == 6u) return "race mode";     /* 6: the lessons, one player */
    if ((*val = s->nroster) < 2u || *val > NN_RIDERS) return "number of riders";
    if ((*val = s->human) >= s->nroster) return "host's place";
    if ((*val = s->slot_of[0]) != s->human) return "host's place";
    if (pid < 1u || pid >= NN_MAXP || (*val = s->slot_of[pid]) >= s->nroster) return "my place";
    for (i = 1; i < NN_MAXP; i++) {
        if ((*val = s->slot_of[i]) == NN_UNSET) continue;
        if (*val >= s->nroster) return "player's place";
        for (j = 0; j < i; j++) if (s->slot_of[j] == *val) return "place given twice";
    }
    for (i = 0; i < s->nroster; i++) {
        const uint8_t *d = s->roster + i * NN_STRIDE;
        *at = i;
        memcpy(val, d, 4);
        if (*val >= NN_RIDERS) return "results place";
        if ((bad = nn_look_bad(d, val)) != NULL) return bad;
        /* the pad port: a table position when it is 0 or more; only the host's
         * own rider has one (nn_load_guest rewrites it) */
        if (i != s->human && (int8_t)(*val = d[0x7D]) >= 0) return "pad";
    }
    *at = NN_UNSET;
    return NULL;
}

/* A bad rider is left out: the guest then rides the one the host's roster has. */
static void nn_take_look_locked(nn_peer *g, int pid, const uint8_t *sent)
{
    uint8_t look[NN_LOOK];
    uint32_t val = 0;
    const char *bad = nn_look_bad(sent, &val);
    if (bad) {
        if (g->look_ok != -1)
            fprintf(stderr, "[NET] player %d: own rider ignored, %s 0x%X is out of range\n", pid, bad, val);
        g->look_ok = -1;
        return;
    }
    memcpy(look, sent, NN_LOOK);
    nn_end_name(look);
    if (g->look_ok != 1 || memcmp(g->look, look, NN_LOOK) != 0)
        fprintf(stderr, "[NET] player %d rides its own character %u (%s)\n", pid, look[0x50], (const char *)look + 4);
    memcpy(g->look, look, NN_LOOK);
    g->look_ok = 1;
}

/* Host, game thread: puts it into the guest's slot. Only what the game's own
 * builder (0x72BD0) fills from the rider: +0x00 is a position in the results
 * table and belongs to the slot, and the speed rating (+0x1E) comes from this
 * copy's own rider table. */
static void nn_put_look(uint32_t desc, const uint8_t *look)
{
    uint32_t j;
    for (j = 0x04; j < 0x1E; j++) MEM8(desc + j) = look[j];
    MEM8(desc + 0x1Eu) = MEM8(0x001B53F0u + look[0x50] * 0x38u + 0x20u);
    for (j = 0x50; j <= 0x58; j++) MEM8(desc + j) = look[j];
    for (j = 0x5C; j < NN_LOOK; j++) MEM8(desc + j) = look[j];
}

/* Receives a packet (network thread), lock held. An answer goes into
 * *reply (returned length) for the sender. Packets to pass on to other
 * guests (host): *fwd_mask. */
static int nn_rx_locked(uint8_t *b, int len, const struct sockaddr_in *from, uint8_t *reply, uint32_t *fwd_mask)
{
    nn_hdr *h = (nn_hdr *)b;
    nn_peer *g;
    int rlen = 0, pid;
    *fwd_mask = 0;
    if (len < (int)sizeof *h || h->magic != NN_MAGIC) { s_n.rx_bad++; return 0; }
    if (h->proto != NN_PROTO) {
        static int warned;
        if (!warned++) fprintf(stderr, "[NET] packet of protocol %u from %s (mine %u): ignored -- update every copy\n",
                               h->proto, inet_ntoa(from->sin_addr), NN_PROTO);
        return 0;
    }
    if (h->type == T_DISCOVER) {
        /* LAN discovery: a host answers whoever asks (no state change) */
        if (!s_cfg.host || s_cfg.relay) return 0;
        nn_hdr_set((nn_hdr *)reply, T_OFFER, 0);
        return sizeof(nn_hdr);
    }

    if (s_cfg.host) {
        /* ── host: from one of the guests ── */
        uint32_t i;
        if ((pid = nn_host_pid_locked(from, h->type)) < 0) return 0;
        g = &s_n.p[pid];
        s_n.rx_pk++; s_n.rx_b += (unsigned)len;
        g->last_rx_ms = nn_now_ms();
        h->pid = (uint8_t)pid;          /* what we forward says who it is from */
        switch (h->type) {
        case T_HELLO: {
            char why[96];
            if (len < (int)sizeof(nn_hello) || nn_settings_differ(&s_set, &((const nn_hello *)b)->set, why, sizeof why)) {
                /* different race settings: refused, with ours so the guest can say what */
                if (len < (int)sizeof(nn_hello)) snprintf(why, sizeof why, "no settings sent");
                if (g->connected || !g->bye) fprintf(stderr, "[NET] player %d refused: settings differ: %s\n", pid, why);
                g->connected = 0; g->bye = 1; s_n.differ = 1;
                nn_hdr_set((nn_hdr *)reply, T_REFUSE, 0);
                memcpy(&((nn_hello *)reply)->set, &s_set, sizeof s_set);
                rlen = sizeof(nn_hello);
                break;
            }
            if (!g->connected || g->bye)
                fprintf(stderr, "[NET] player %d connected from %s:%u\n", pid, inet_ntoa(from->sin_addr),
                        ntohs(from->sin_port));
            g->connected = 1; g->bye = 0; s_n.differ = 0;
            nn_hdr_set((nn_hdr *)reply, T_WELCOME, 0);
            ((nn_hdr *)reply)->pid = (uint8_t)pid;
            rlen = sizeof(nn_hdr);
            break;
        }
        case T_HB: g->connected = 1; g->bye = 0; break;
        case T_REQ_SETUP: {
            /* load = the last race this guest played (0xFFFF: none) */
            if (len >= (int)sizeof(nn_req_look)) nn_take_look_locked(g, pid, ((const nn_req_look *)b)->look);
            int ok = s_n.setup_load >= 0 && s_n.setup_load != (int)h->load
                     && s_n.setup.slot_of[pid] != NN_UNSET
                     && (s_n.go_load != s_n.setup_load || (s_n.go.active & NN_BIT(pid)));
            if (ok) {
                if (g->joined_load != s_n.setup_load)
                    fprintf(stderr, "[NET] player %d joins race %d (slot %u)\n", pid, s_n.setup_load,
                            s_n.setup.slot_of[pid]);
                g->joined_load = s_n.setup_load;
                memcpy(reply, &s_n.setup, sizeof s_n.setup); rlen = sizeof s_n.setup;
            } else if (s_n.setup_load >= 0) {
                nn_hdr_set((nn_hdr *)reply, T_LATE, s_n.setup_load); rlen = sizeof(nn_hdr);
            }
            break;
        }
        case T_REQ_SEED:
            if (len >= (int)sizeof(nn_seed) && s_n.seed_seq == (int)((const nn_seed *)b)->seq) {
                memcpy(reply, &s_n.seed, sizeof s_n.seed); rlen = sizeof s_n.seed;
            }
            break;
        case T_REQ_GO:
            g->ready_load = h->load;
            if (s_n.go_load == (int)h->load) {
                if (s_n.go.active & NN_BIT(pid)) { memcpy(reply, &s_n.go, sizeof s_n.go); rlen = sizeof s_n.go; }
                else { nn_hdr_set((nn_hdr *)reply, T_LATE, h->load); rlen = sizeof(nn_hdr); }
            }
            break;
        case T_NOGO: g->nogo_load = h->load; break;
        case T_AT4:
            g->at4_load = h->load;
            if (s_n.my_at4_load == (int)h->load) { nn_hdr_set((nn_hdr *)reply, T_AT4_ACK, h->load); rlen = sizeof(nn_hdr); }
            break;
        case T_AT4_ACK:
            /* the guest answers our AT4 even after it left the GO barrier: if
             * its own AT4 was lost, this is what lets us go on */
            g->at4_load = h->load;
            break;
        case T_TICK:
            if (len < NN_TICK_NOSNAP || len > (int)sizeof(nn_tick)) break;      /* passed on as it is */
            nn_store_tick(g, (const nn_tick *)b, len);
            if (s_n.go_load == (int)h->load) *fwd_mask = s_n.go.active & ~NN_BIT(pid);
            break;
        case T_END:
            g->end_load = h->load;
            if (s_n.go_load == (int)h->load) *fwd_mask = s_n.go.active & ~NN_BIT(pid);
            break;
        case T_BYE:
            if (!g->bye) fprintf(stderr, "[NET] player %d left (BYE)\n", pid);
            g->bye = 1;
            for (i = 1; i < NN_MAXP; i++) if (i != (uint32_t)pid && s_n.p[i].used) *fwd_mask |= NN_BIT(i);
            break;
        default: break;
        }
        if (*fwd_mask) s_n.fwd_pk++;
        return rlen;
    }

    /* ── guest: only from the host (or the relay) ── */
    if (s_cfg.relay) {
        if (!nn_same_addr(from, &s_cfg.relay_addr)) return 0;
    } else if (s_cfg.discover && !s_n.p[0].used) {
        /* first OFFER wins; HELLO then goes to that address only, so both
         * sides use the same pair of addresses */
        if (h->type == T_OFFER) {
            s_n.p[0].addr = *from; s_n.p[0].used = 1;
            s_n.p[0].last_rx_ms = nn_now_ms();
            fprintf(stderr, "[NET] found a host at %s:%u\n", inet_ntoa(from->sin_addr), ntohs(from->sin_port));
        }
        return 0;
    } else if (!nn_same_addr(from, &s_n.p[0].addr)) {
        return 0;
    }
    s_n.rx_pk++; s_n.rx_b += (unsigned)len;
    s_n.p[0].last_rx_ms = nn_now_ms();
    pid = h->pid;
    g = (pid >= 0 && pid < (int)NN_MAXP) ? &s_n.p[pid] : NULL;
    switch (h->type) {
    case T_REFUSE:
        if (len >= (int)sizeof(nn_hello) && !s_n.refused) {
            char why[96];
            if (!nn_settings_differ(&s_set, &((const nn_hello *)b)->set, why, sizeof why))
                snprintf(why, sizeof why, "settings changed since");
            fprintf(stderr, "[NET] the host refused this copy: race settings differ: %s. "
                    "Use the same game version, track pack and assist / speed settings on every device. Solo.\n", why);
        }
        s_n.refused = s_n.differ = 1;
        break;
    case T_WELCOME:
        if (!s_n.p[0].connected || s_n.my_pid != pid)
            fprintf(stderr, "[NET] connected to the host: I am player %d\n", pid);
        if (pid > 0 && pid < (int)NN_MAXP) s_n.my_pid = pid;
        s_n.p[0].connected = 1; s_n.p[0].bye = 0; s_n.ever = 1; s_n.differ = 0;
        break;
    case T_HB: {
        uint32_t i;
        if (len >= (int)sizeof(nn_hb)) {
            s_n.alive = ((const nn_hb *)b)->alive;
            for (i = 1; i < NN_MAXP; i++) if (s_n.alive & NN_BIT(i)) s_n.p[i].bye = 0;
        }
        s_n.p[0].bye = 0;
        break;
    }
    case T_SETUP:
        if (len == (int)sizeof(nn_setup)) { s_n.r_setup = *(const nn_setup *)b; s_n.r_setup_load = h->load; }
        break;
    case T_LATE: s_n.late_load = h->load; break;
    case T_SEED:
        if (len == (int)sizeof(nn_seed)) { s_n.r_seed = *(const nn_seed *)b; s_n.r_seed_seq = (int)s_n.r_seed.seq; }
        break;
    case T_GO:
        if (len == (int)sizeof(nn_go)) { s_n.r_go = *(const nn_go *)b; s_n.r_go_load = h->load; }
        break;
    case T_TICK:
        if (g && pid != s_n.my_pid && len >= NN_TICK_NOSNAP) nn_store_tick(g, (const nn_tick *)b, len);
        break;
    case T_AT4:
        s_n.p[0].at4_load = h->load;
        if (s_n.my_at4_load == (int)h->load) { nn_hdr_set((nn_hdr *)reply, T_AT4_ACK, h->load); rlen = sizeof(nn_hdr); }
        break;
    case T_AT4_ACK: s_n.p[0].at4_load = h->load; break;
    case T_END:     if (g) g->end_load = h->load; break;
    case T_BYE:
        if (g && !g->bye) fprintf(stderr, pid ? "[NET] player %d left (BYE)\n" : "[NET] the host left (BYE)\n", pid);
        if (g) g->bye = 1;
        if (g && pid) s_n.alive &= ~NN_BIT(pid);
        break;
    default: break;
    }
    return rlen;
}

/* Guest looking for a host: DISCOVER to the LAN broadcast and to this
 * machine (several copies on one computer; Windows does not always loop
 * broadcasts back). */
static void nn_discover_send(void)
{
    struct sockaddr_in a;
    nn_hdr h;
    nn_hdr_set(&h, T_DISCOVER, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)s_cfg.port);
    a.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    nn_sendto(&h, sizeof h, &a);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    nn_sendto(&h, sizeof h, &a);
}

static void nn_relay_register(void)
{
    nn_reg r;
    memset(&r, 0, sizeof r);
    r.magic = NN_REG_MAGIC;
    r.role = (uint8_t)(s_cfg.host ? 1 : 2);
    memcpy(r.room, s_cfg.room, sizeof r.room);
    nn_sendto(&r, sizeof r, &s_cfg.relay_addr);
}

#define NN_FORGET_MS 10000.0
static void nn_heartbeat(void)
{
    if (s_cfg.host) {
        /* to every guest we know, with who is alive */
        nn_hb hb;
        nn_hdr_set(&hb.h, T_HB, 0);
        nn_lock(); hb.alive = nn_alive_mask_locked(); nn_unlock();
        nn_send_to(0xFFFFFFFEu, &hb, sizeof hb);
    } else {
        int connected, have, lost, gone;
        nn_lock();
        connected = s_n.p[0].connected; have = s_n.p[0].used;
        lost = connected && !nn_alive_locked(0);
        if (lost) s_n.p[0].connected = 0;
        /* a discovered host silent for NN_FORGET_MS: look for any host again
         * (it quit and someone else hosts, or its address changed) */
        gone = s_cfg.discover && have && (!connected || lost)
               && nn_now_ms() - s_n.p[0].last_rx_ms > NN_FORGET_MS;
        if (gone) { s_n.p[0].used = 0; s_n.refused = 0; have = 0; }
        nn_unlock();
        if (lost) fprintf(stderr, "[NET] the host is not answering: calling it again\n");
        if (gone) fprintf(stderr, "[NET] the host is gone: looking for a host on the LAN\n");
        if (!have) nn_discover_send();
        else if (!connected || lost) {
            nn_hello hl;
            int refused;
            nn_hdr_set(&hl.h, T_HELLO, 0);
            nn_lock(); hl.set = s_set; refused = s_n.refused; nn_unlock();
            if (!refused) nn_send_to(1u, &hl, sizeof hl);   /* refused: nothing more until restart */
        }
        else nn_send_small(T_HB, 0);
    }
}

static void nn_thread_body(void)
{
    static uint8_t buf[4096], reply[4096];
    double next_hb = 0, next_reg = 0;
    while (!s_quit) {
        fd_set rs;
        struct timeval tv = { 0, 50000 };
        double now;
        FD_ZERO(&rs); FD_SET(s_sock, &rs);
        if (select((int)s_sock + 1, &rs, 0, 0, &tv) > 0) {
            struct sockaddr_in from;
#ifdef _WIN32
            int fl = sizeof from;
#else
            socklen_t fl = sizeof from;
#endif
            int n, rlen;
            uint32_t fwd;
            n = (int)recvfrom(s_sock, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
            if (n > 0) {
                nn_lock();
                rlen = nn_rx_locked(buf, n, &from, reply, &fwd);
                nn_unlock();
                if (rlen) nn_sendto(reply, rlen, &from);
                if (fwd) nn_send_to(fwd, buf, n);
            }
        }
        now = nn_now_ms();
        if (s_cfg.relay && now >= next_reg) { next_reg = now + 1000.0; nn_relay_register(); }
        if (now >= next_hb) { next_hb = now + 200.0; nn_heartbeat(); }
    }
    s_thread_live = 0;
}
#ifdef _WIN32
static DWORD WINAPI nn_thread_w(LPVOID u) { (void)u; nn_thread_body(); return 0; }
#else
static void *nn_thread_p(void *u) { (void)u; nn_thread_body(); return NULL; }
#endif

static void nn_bye(void)
{
    if (g_np_net_on) {
        nn_hdr h;
        nn_hdr_set(&h, T_BYE, s_r.load);
        nn_send_to(0xFFFFFFFEu, &h, sizeof h);
        nn_send_to(0xFFFFFFFEu, &h, sizeof h);
    }
    nn_mlock_release();
}

static int nn_alive(uint32_t pid)
{
    int r;
    nn_lock(); r = nn_alive_locked(pid); nn_unlock();
    return r;
}

/* The freeze watchdog (Windows, crashreport.c) would report a netplay wait
 * (start gate, a late joiner's loading screen) as a freeze: mark it as a
 * wait on purpose while it lasts. */
#if defined(_WIN32) && !defined(__ANDROID__)
void crashreport_hold(unsigned ms);
#define nn_hold(ms) crashreport_hold(ms)
#else
#define nn_hold(ms) ((void)0)
#endif

/* Bounded wait on the game thread: 1 if cond() becomes true. resend() is
 * called again every 100 ms (guest requests). A guest gives up when the
 * host it had is lost. */
static int nn_wait_body(int (*cond)(void), void (*resend)(void), const char *what)
{
    double t0 = nn_now_ms(), next = 0, now;
    for (;;) {
        int ever;
        now = nn_now_ms();
        nn_hold(5000);
        if (cond()) {
            fprintf(stderr, "[NET] %s: %.0f ms of waiting\n", what, now - t0);
            return 1;
        }
        if (!s_cfg.host) {
            int refused;
            nn_lock(); refused = s_n.refused; nn_unlock();
            if (refused) return 0;
        }
        if (!s_cfg.host) {
            nn_lock(); ever = s_n.ever; nn_unlock();
            if (ever && !nn_alive(0) && now - t0 > s_cfg.timeout_ms) {
                fprintf(stderr, "[NET] %s: the host is lost -> solo for this race\n", what);
                return 0;
            }
        }
        if (now - t0 > s_cfg.wait_ms) {
            fprintf(stderr, "[NET] %s: nothing after %.0f s\n", what, s_cfg.wait_ms / 1000.0);
            return 0;
        }
        if (resend && now >= next) { resend(); next = now + 100.0; }
        nn_sleep1();
    }
}

static int nn_wait(int (*cond)(void), void (*resend)(void), const char *what)
{
    int r = nn_wait_body(cond, resend, what);
    nn_hold(0);
    return r;
}

/* ── Loading: roster and [0x1DEC9C] (0xAC9B0, before the original) ── */
static int c_setup(void)
{
    int r, late, mine;
    static int said = -1;
    nn_lock();
    r = s_n.r_setup_load >= 0 && s_n.r_setup_load != s_r.last_race && s_n.my_pid > 0;
    late = s_n.late_load; mine = s_n.r_setup_load;
    nn_unlock();
    if (!r && late >= 0 && late != said && late != mine) {
        said = late;
        fprintf(stderr, "[NET] the host is racing (race %d): waiting on this screen for its next race\n", late);
    }
    return r;
}
static uint8_t s_mylook[NN_LOOK];
static int s_mylook_ok;
static void q_setup(void)
{
    int last = s_r.last_race >= 0 ? s_r.last_race : 0xFFFF;
    if (s_cfg.own && s_mylook_ok) {
        nn_req_look q;
        memset(&q, 0, sizeof q);
        nn_hdr_set(&q.h, T_REQ_SETUP, last);
        memcpy(q.look, s_mylook, NN_LOOK);
        nn_send(&q, sizeof q);
    } else nn_send_small(T_REQ_SETUP, last);
}
/* Guest, XBOX_NET_OWN: my rider as my own menus built it (the human entry of
 * my roster, before the host's roster is copied over it). */
static void nn_capture_look(void)
{
    uint32_t n = MEM32(NN_ROSTER_N), i, j;
    if (n > NN_MAXR) n = NN_MAXR;
    for (i = 0; i < n; i++)
        if ((int8_t)MEM8(NN_ROSTER_VA + i * NN_STRIDE + 0x7Du) >= 0) {
            for (j = 0; j < NN_LOOK; j++) s_mylook[j] = MEM8(NN_ROSTER_VA + i * NN_STRIDE + j);
            if (!s_mylook_ok) fprintf(stderr, "[NET] own rider: character %u, sent to the host\n", MEM32(NN_ROSTER_VA + i * NN_STRIDE + 0x50u));
            s_mylook_ok = 1;
            return;
        }
}

static void nn_load_host(void)
{
    uint32_t n = MEM32(NN_ROSTER_N), i, h = NN_UNSET, nh = 0, c, nc = 0;
    uint32_t cand[NN_MAXR];
    nn_setup *s = &s_n.setup;
    nn_settings_capture();
    if (n > NN_MAXR) n = NN_MAXR;
    if (s_cfg.track_req != NN_UNSET) {
        fprintf(stderr, "[NET] load %d (host): XBOX_NET_TRACK: track %u -> %u\n", s_r.load, MEM32(0x001DEC90u),
                s_cfg.track_req);
        MEM32(0x001DEC90u) = s_cfg.track_req;
    }
    for (i = 0; i < n; i++)
        if ((int8_t)MEM8(NN_ROSTER_VA + i * NN_STRIDE + 0x7Du) >= 0) { if (h == NN_UNSET) h = i; nh++; }
    if (h == NN_UNSET || nh != 1 || n < 2) {
        fprintf(stderr, "[NET] load %d: roster of %u entries, %u human(s): solo\n", s_r.load, n, nh);
        s_r.solo = 1;
        return;
    }
    /* guests' slots: XBOX_NET_SLOT first, then from the far end of the
     * roster (away from the host's own start) */
    if (s_cfg.slot_req != NN_UNSET && s_cfg.slot_req < n && s_cfg.slot_req != h) cand[nc++] = s_cfg.slot_req;
    for (c = 0; c < n; c++) {
        uint32_t k = h < n / 2u ? n - 1u - c : c, j, dup = 0;
        if (k == h) continue;
        for (j = 0; j < nc; j++) if (cand[j] == k) dup = 1;
        if (!dup) cand[nc++] = k;
    }
    s_r.human = h;
    s_r.my_pid = 0;
    nn_lock();
    nn_hdr_set(&s->h, T_SETUP, s_r.load);
    s->track = MEM32(0x001DEC90u); s->mode = MEM32(0x001DEC94u); s->seed9c = MEM32(0x001DEC9Cu);
    s->diff = MEM32(0x001DECACu);
    s->diff_wc = MEM32(0x001DECA4u);
    s->set = s_set;
    s->nroster = n; s->human = h;
    s->slot_of[0] = h;
    for (i = 1; i < NN_MAXP; i++) s->slot_of[i] = (i - 1u < nc && i < s_cfg.max_players) ? cand[i - 1u] : NN_UNSET;
    memcpy(s_r.slot_of, s->slot_of, sizeof s_r.slot_of);
    for (i = 1; i < NN_MAXP; i++) {
        /* guests' own riders (XBOX_NET_OWN), before the original loads the race */
        uint32_t k = s->slot_of[i], was;
        if (k == NN_UNSET || k >= n || s_n.p[i].look_ok != 1 || !s_n.p[i].connected || s_n.p[i].bye) continue;
        was = MEM32(NN_ROSTER_VA + k * NN_STRIDE + 0x50u);
        nn_put_look(NN_ROSTER_VA + k * NN_STRIDE, s_n.p[i].look);
        fprintf(stderr, "[NET] load %d (host): player %u's own rider in slot %u: character %u (was %u)\n", s_r.load, i,
                k, MEM32(NN_ROSTER_VA + k * NN_STRIDE + 0x50u), was);
    }
    memset(s->roster, 0, sizeof s->roster);
    for (i = 0; i < n * NN_STRIDE; i++) s->roster[i] = MEM8(NN_ROSTER_VA + i);
    s_n.setup_load = s_r.load;
    nn_unlock();
    fprintf(stderr, "[NET] load %d (host): track=%u roster=%u human=%u, up to %u guests, published\n",
            s_r.load, s->track, n, h, nc < s_cfg.max_players - 1u ? nc : s_cfg.max_players - 1u);
}

static void nn_load_guest(void)
{
    nn_setup s;
    uint32_t i, track = MEM32(0x001DEC90u), me;
    int pid;
    if (s_cfg.own) nn_capture_look();
    if (!nn_wait(c_setup, q_setup, "host roster")) { s_r.solo = 1; return; }
    nn_lock(); s = s_n.r_setup; pid = s_n.my_pid; nn_unlock();
    nn_settings_capture();
    {
        char why[96];
        nn_settings mine;
        nn_lock(); mine = s_set; nn_unlock();
        if (nn_settings_differ(&mine, &s.set, why, sizeof why)) {
            fprintf(stderr, "[NET] race %u: race settings differ from the host's: %s. Solo for this race "
                    "(use the same assist / speed settings on every device)\n", s.h.load, why);
            s_r.solo = 1;
            s_r.last_race = s.h.load;
            nn_send_small(T_NOGO, s.h.load);
            nn_send_small(T_NOGO, s.h.load);
            return;
        }
    }
    s_r.load = s.h.load;            /* the host's race id from here on */
    s_r.last_race = s_r.load;
    s_r.my_pid = pid;
    {   /* nothing of the host's is written before all of it is checked: a bad
         * one leaves this copy its own race */
        uint32_t val = 0, at;
        const char *bad = nn_setup_bad(&s, (uint32_t)pid, &val, &at);
        if (bad) {
            char who[24] = "";
            if (at != NN_UNSET) snprintf(who, sizeof who, "rider %u, ", at);
            fprintf(stderr, "[NET] race %d: bad race data from the host (%s%s 0x%X): solo\n", s_r.load, who, bad, val);
            s_r.solo = 1;
            nn_send_small(T_NOGO, s_r.load);
            nn_send_small(T_NOGO, s_r.load);
            return;
        }
    }
    for (i = 0; i < s.nroster; i++) nn_end_name(s.roster + i * NN_STRIDE);
    me = s.slot_of[pid];
    if (s.track != track || s.mode != MEM32(0x001DEC94u)) {
        /* the host's track and mode, written before the original loads them:
         * either one alone may differ */
        fprintf(stderr, "[NET] race %d: local track %u mode %u -> host track %u mode %u\n",
                s_r.load, track, MEM32(0x001DEC94u), s.track, s.mode);
        MEM32(0x001DEC90u) = s.track;
        MEM32(0x001DEC94u) = s.mode;
        track = s.track;
    }
    for (i = 0; i < s.nroster * NN_STRIDE; i++) MEM8(NN_ROSTER_VA + i) = s.roster[i];
    MEM8(NN_ROSTER_VA + s.human * NN_STRIDE + 0x7Du) = 0xFFu;   /* the host = driven AI */
    MEM8(NN_ROSTER_VA + me * NN_STRIDE + 0x7Du) = 0x00u;        /* me = port 0 */
    MEM32(NN_ROSTER_N) = s.nroster;
    MEM32(0x001DEC9Cu) = s.seed9c;
    if (MEM32(0x001DECACu) != s.diff)
        fprintf(stderr, "[NET] race %d: AI difficulty %u -> host's %u\n", s_r.load, MEM32(0x001DECACu), s.diff);
    MEM32(0x001DECACu) = s.diff;          /* same AI on every copy (physics-ai.md) */
    MEM32(0x001DECA4u) = s.diff_wc;       /* World Circuit tier, same reason */
    s_r.human = me;
    memcpy(s_r.slot_of, s.slot_of, sizeof s_r.slot_of);
    fprintf(stderr, "[NET] race %d (guest): host roster copied (%u entries), me=player %d slot %u, host slot %u, "
            "track=%u\n", s_r.load, s.nroster, pid, me, s.human, track);
}

static void hook_AC9B0(void)
{
    uint32_t ecx = g_ecx;
    s_r.load++;
    s_r.solo = 0;
    s_r.seed_seq = 0;
    s_r.race = 0;
    s_r.remote = 0;
    if (s_cfg.host) nn_load_host();
    else nn_load_guest();
    g_ecx = ecx;
    sub_000AC9B0();
}

/* ── 0x2E040: [0x1DEC98] (before the original) ── */
static int c_seed(void)
{
    int r;
    nn_lock(); r = s_n.r_seed_seq == s_r.seed_seq; nn_unlock();
    return r;
}
static void q_seed(void)
{
    nn_seed q;
    memset(&q, 0, sizeof q);
    nn_hdr_set(&q.h, T_REQ_SEED, s_r.load);
    q.seq = (uint32_t)s_r.seed_seq;
    nn_send_to(1u, &q, sizeof q);
}

static void hook_2E040(void)
{
    uint32_t ecx = g_ecx;
    s_r.seed_seq = (s_r.load << 8) + ((s_r.seed_seq + 1) & 0xFF);
    if (!s_r.solo) {
        if (s_cfg.host) {
            nn_lock();
            nn_hdr_set(&s_n.seed.h, T_SEED, s_r.load);
            s_n.seed.seq = (uint32_t)s_r.seed_seq;
            s_n.seed.seed98 = MEM32(0x001DEC98u);
            s_n.seed_seq = s_r.seed_seq;
            nn_unlock();
        } else if (nn_wait(c_seed, q_seed, "host race seed")) {
            uint32_t v;
            nn_lock(); v = s_n.r_seed.seed98; nn_unlock();
            MEM32(0x001DEC98u) = v;
        }
    }
    g_ecx = ecx;
    sub_0002E040();
}

/* ── Barrier (start of state 3) and pacing, before every command ── */

/* Host: the guests expected at this race = alive ones + those who asked for
 * its roster; done when every one of them is ready or said NOGO (and at
 * least one is there). */
static uint32_t s_ready_mask, s_expect_mask;
static int c_ready(void)
{
    uint32_t i, ready = 0, expect = 0, nogo = 0;
    nn_lock();
    for (i = 1; i < NN_MAXP; i++) {
        nn_peer *g = &s_n.p[i];
        int alive = nn_alive_locked(i);
        if (s_n.setup.slot_of[i] == NN_UNSET || !g->used || !alive) continue;   /* lost: not waited for */
        expect |= NN_BIT(i);
        if (g->ready_load == s_r.load) ready |= NN_BIT(i);
        else if (g->nogo_load == s_r.load) nogo |= NN_BIT(i);
    }
    nn_unlock();
    s_ready_mask = ready; s_expect_mask = expect;
    return expect && (ready | nogo) == expect;
}
static int c_go(void)
{
    int r;
    nn_lock(); r = s_n.r_go_load == s_r.load || s_n.late_load == s_r.load; nn_unlock();
    return r;
}
static void q_go(void) { nn_send_small(T_REQ_GO, s_r.load); }

static float nn_sphere_off(uint32_t rider);

static void nn_stats(const char *why)
{
    unsigned long long tp, tb, rp, rb, fw;
    double dt = nn_now_ms() - s_r.t_barrier;
    uint32_t p;
    nn_lock(); tp = s_n.tx_pk; tb = s_n.tx_b; rp = s_n.rx_pk; rb = s_n.rx_b; fw = s_n.fwd_pk; nn_unlock();
    fprintf(stderr, "[NET] %s: race %d, sent %llu pk %llu B, received %llu pk %llu B, forwarded %llu; %.0f B/s out; "
            "pacing %llu waits (%.0f ms), %llu give-ups, %llu suspensions\n", why, s_r.load, tp, tb, rp, rb, fw,
            dt > 0 ? (double)tb * 1000.0 / dt : 0.0, s_r.n_pace_wait, s_r.pace_ms, s_r.n_pace_giveup,
            s_r.n_pace_susp);
    for (p = 0; p < NN_MAXP; p++) {
        const nn_remote *q = &s_r.rp[p];
        uint32_t race = nn_race_ptr(), rider = 0;
        float so = -1.0f;
        if (!(s_r.remote & NN_BIT(p))) continue;
        if (race && s_r.slot_of[p] < MEM32(race + 0x88u)) rider = MEM32(race + 0xC4u + 4u * s_r.slot_of[p]);
        if (rider >= 0x1000u) so = nn_sphere_off(rider);
        fprintf(stderr, "[NET]   player %u (slot %u): exact=%llu repeated=%llu snapshots=%llu (late %llu) AI=%llu "
                "lost %llux; gap before correction avg=%.1f max=%.1f; bad snapshots %llu, blow-ups %llu, spheres off %.0f (max %.0f); resets %llu (placed %llu)\n", p,
                s_r.slot_of[p], q->n_exact, q->n_held, q->n_snap, q->n_extrap, q->n_ai, q->n_lost,
                q->err_n ? q->err_sum / (double)q->err_n : 0.0, q->err_max, q->n_bad, q->n_blow, so, q->sph_max, q->n_reset, q->n_place);
    }
    fflush(stderr);
}

static void nn_new_race(uint32_t race)
{
    s_r.race = race;
    s_r.barrier_done = 0;
    s_r.rf0 = 0;
    s_r.last_ev = NN_UNSET;
    s_r.paced_rf = 0xFFFFFFFFu;
    s_r.last_rf = 0;
    memset(s_r.rp, 0, sizeof s_r.rp);
    { uint32_t p; for (p = 0; p < NN_MAXP; p++) s_r.rp[p].last_snap_k = -1; }
    s_r.n_sent_snap = 0;
    s_r.n_pace_wait = s_r.n_pace_giveup = s_r.n_pace_susp = 0; s_r.pace_ms = 0;
    s_r.pace_off = s_r.pace_fail_run = s_r.go4_done = 0;
    nn_lock(); s_n.tx_pk = s_n.tx_b = s_n.rx_pk = s_n.rx_b = s_n.fwd_pk = 0; nn_unlock();
}

/* lock held: the slowest remote player still racing (latest tick), or
 * INT32_MAX when none is */
static int32_t nn_min_latest_locked(void)
{
    int32_t m = 0x7FFFFFFF;
    uint32_t p;
    for (p = 0; p < NN_MAXP; p++) {
        const nn_peer *g = &s_n.p[p];
        int32_t l;
        if (!(s_r.remote & NN_BIT(p)) || !nn_alive_locked(p) || g->end_load == s_r.load) continue;
        l = g->tick_load == s_r.load ? g->latest_k : -1;
        if (l < m) m = l;
    }
    return m;
}

static void nn_before(void)
{
    uint32_t race = nn_race_ptr(), st, rf, i;
    if (!race) return;
    if (race != s_r.race) nn_new_race(race);
    if (s_r.solo) return;
    if (s_r.barrier_done) {
        int32_t k;
        rf = MEM32(race + 0x18u);
        if (rf < s_r.last_rf) {
            /* race+0x18 went back: replay / restart -- nothing more for this race */
            nn_stats("replay or restart, netplay over for this race");
            s_r.solo = 1;
            nn_send_small(T_END, s_r.load);
            nn_send_small(T_END, s_r.load);
            return;
        }
        s_r.last_rf = rf;
        if (!s_r.go4_done && MEM32(race + 0x1Cu) == 4u) {
            /* GO barrier: every copy shows GO together (2 s at most). Guests
             * wait for the host; the host waits for every guest. */
            double t0 = nn_now_ms(), next = 0, now;
            int ok = 0;
            s_r.go4_done = 1;
            nn_lock(); s_n.my_at4_load = s_r.load; nn_unlock();
            for (;;) {
                now = nn_now_ms();
                if (now >= next) { nn_send_small(T_AT4, s_r.load); next = now + 20.0; }
                nn_lock();
                if (s_cfg.host) {
                    ok = 1;
                    for (i = 1; i < NN_MAXP; i++)
                        if ((s_r.remote & NN_BIT(i)) && nn_alive_locked(i) && s_n.p[i].at4_load != s_r.load
                            && s_n.p[i].end_load != s_r.load) ok = 0;
                } else {
                    ok = s_n.p[0].at4_load == s_r.load || s_n.p[0].end_load == s_r.load || !nn_alive_locked(0);
                }
                nn_unlock();
                if (ok || now - t0 > 2000.0) break;
                nn_yield();
            }
            fprintf(stderr, "[NET] GO barrier: %s after %.1f ms\n", ok ? "all here" : "timed out", nn_now_ms() - t0);
        }
        if (!s_cfg.pace || s_r.pace_off || rf == s_r.paced_rf) return;
        s_r.paced_rf = rf;
        k = (int32_t)(rf - s_r.rf0);
        if (k > s_cfg.pace) {
            double t0 = nn_now_ms(), t = 0;
            int ok = 0, waited = 0;
            int32_t latest;
            nn_lock(); latest = nn_min_latest_locked(); nn_unlock();
            if (s_r.pace_fail_run >= 10) {
                if (latest == s_r.pace_susp_k) return;
                s_r.pace_fail_run = 0;
            }
            for (;;) {
                nn_lock(); latest = nn_min_latest_locked(); nn_unlock();
                ok = latest >= k - s_cfg.pace;
                t = nn_now_ms() - t0;
                if (ok || t > 100.0) break;
                waited = 1;
                nn_yield();
            }
            if (waited) { s_r.n_pace_wait++; s_r.pace_ms += t; }
            if (!ok) {
                s_r.n_pace_giveup++;
                if (++s_r.pace_fail_run == 10) { s_r.pace_susp_k = latest; s_r.n_pace_susp++; }
            } else {
                s_r.pace_fail_run = 0;
            }
        }
        return;
    }
    st = MEM32(race + 0x1Cu);
    if (st != 3u) return;
    rf = MEM32(race + 0x18u);
    if (s_cfg.host) {
        int got = nn_wait(c_ready, 0, "countdown (guests ready)");
        uint32_t active = s_ready_mask;
        if (!got && active)
            fprintf(stderr, "[NET] starting with the players who are ready (0x%X of 0x%X)\n", active, s_expect_mask);
        if (!active) { fprintf(stderr, "[NET] no player ready: solo for this race\n"); s_r.solo = 1; }
        nn_lock();
        nn_hdr_set(&s_n.go.h, T_GO, s_r.load);
        for (i = 0; i < 6; i++) {
            s_n.go.rng_a[i] = MEM32(NN_RNG_A_VA + 4u * i);
            s_n.go.rng_b[i] = MEM32(NN_RNG_B_VA + 4u * i);
        }
        s_n.go.active = active;
        s_n.go_load = s_r.load;         /* also with none: later askers hear LATE */
        nn_unlock();
        if (s_r.solo) return;
        s_r.remote = active;
        nn_send(&s_n.go, sizeof s_n.go);
    } else {
        nn_go g;
        int late;
        if (!nn_wait(c_go, q_go, "countdown (host GO)")) { s_r.solo = 1; return; }
        nn_lock(); g = s_n.r_go; late = s_n.r_go_load != s_r.load; nn_unlock();
        if (late || !(g.active & NN_BIT(s_r.my_pid))) {
            fprintf(stderr, "[NET] the host started race %d without me: solo, next race together\n", s_r.load);
            s_r.solo = 1;
            return;
        }
        for (i = 0; i < 6; i++) {
            MEM32(NN_RNG_A_VA + 4u * i) = g.rng_a[i];
            MEM32(NN_RNG_B_VA + 4u * i) = g.rng_b[i];
        }
        s_r.remote = (g.active | 1u) & ~NN_BIT(s_r.my_pid);
    }
    for (i = 0; i < NN_MAXP; i++)
        if ((s_r.remote & NN_BIT(i)) && (s_r.slot_of[i] >= MEM32(race + 0x88u) || s_r.slot_of[i] == s_r.human)) {
            fprintf(stderr, "[NET] player %u: slot %u not in this race: left to the AI\n", i, s_r.slot_of[i]);
            s_r.remote &= ~NN_BIT(i);
        }
    s_r.rf0 = rf;
    s_r.barrier_done = 1;
    s_r.t_barrier = nn_now_ms();
    fprintf(stderr, "[NET] countdown together: race %d, my slot %u, players 0x%X\n", s_r.load, s_r.human,
            s_r.remote | NN_BIT((uint32_t)s_r.my_pid));
}

/* Sanity bounds. Course positions are in cm and stay well inside 1e7 (100
 * km); riders move at most a few thousand cm/s. A snapshot outside them is a
 * bad read: rejected. A correction over NN_BLOWUP (500 m) means this copy's
 * rider went wild (seen once: 3e6 cm for 2 ticks after a take-off). The
 * snapshot is right then, so it is applied, but the gap is counted apart
 * and the last ticks are logged. */
#define NN_POS_MAX 1.0e7f
#define NN_VEL_MAX 1.0e5f
#define NN_BLOWUP  50000.0f
static int nn_floats_ok(const uint8_t *b, uint32_t n, float lim)
{
    float f;
    for (; n; n--, b += 4) { memcpy(&f, b, 4); if (!(f > -lim && f < lim)) return 0; }     /* false for NaN too */
    return 1;
}

/* A snapshot (R+0x170..+0x1BF, then R+0x454 and +0x458) this copy can use.
 * Physics modes go up to 6 and events up to 22 (the game's own tables). Not
 * all of it is numbers with a point: +0x19C is a whole number, -1 at the
 * start, and the fourth words of the vectors hold anything. */
static int nn_snap_ok(const uint8_t *s)
{
    uint32_t st[2];
    memcpy(st, s + 0x50, 8);
    return nn_floats_ok(s + 0x00, 3, NN_POS_MAX) && nn_floats_ok(s + 0x10, 3, NN_VEL_MAX)
           && nn_floats_ok(s + 0x24, 2, 1.0e9f)                                    /* +0x194, +0x198 */
           && nn_floats_ok(s + 0x30, 4, 10.0f) && nn_floats_ok(s + 0x40, 3, 10.0f) /* the board's turn, its side axis */
           && st[0] <= 6u && st[1] <= 22u;
}

/* Guest thiscall on the rider with one argument and `ret 4` (the setters
 * 0x021570 physics mode, 0x01E590 event state). Registers kept. */
static void nn_rider_call(void (*fn)(void), uint32_t rider, uint32_t arg)
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp;
    g_esp = (esp0 - 0x40u) & ~0xFu;
    g_esp -= 4; MEM32(g_esp) = arg;
    g_esp -= 4; MEM32(g_esp) = 0;              /* return address */
    g_ecx = rider;
    fn();
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
}

/* Rider_TranslateCollision 0x0384C0 (thiscall rider, &delta: a 16-aligned
 * vec4, ret 4): moves the collision spheres R+0x4A0, the broad-phase box and
 * the world-grid entry by delta. Writing R+0x170 alone leaves them behind
 * (docs/re/notes/rider-air-states.md section 5): a remote rider's spheres drifted by
 * every correction, and a crash tumble, whose body starts at the spheres,
 * then started hundreds of metres away. */
static void nn_rider_translate(uint32_t rider, const float d[3])
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp;
    uint32_t buf = (esp0 - 0x40u) & ~0xFu;
    MEMF(buf + 0x0u) = d[0]; MEMF(buf + 0x4u) = d[1]; MEMF(buf + 0x8u) = d[2]; MEMF(buf + 0xCu) = 0.0f;
    g_esp = buf;
    g_esp -= 4; MEM32(g_esp) = buf;
    g_esp -= 4; MEM32(g_esp) = 0;              /* return address */
    g_ecx = rider;
    sub_000384C0();
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
}

/* The end of a reset, at the owner's spot: Rider_PlaceAt 0x0344A0 as the
 * respawn 0x035660 calls it (a drop-in from [0x187C00] = 101.46 above the
 * ground, physics 1 / RiderEvent 13), with the owner's position and velocity.
 * PlaceAt leaves the reset state the game's way and resets the trail; the
 * snapshot's kinematics are written over it afterwards. Then the AI-path and
 * race-line node caches are cleared (respawn-teleport.md). */
static void nn_rider_place(uint32_t rider, const float pos[3], const float v[3])
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp;
    uint32_t buf = (esp0 - 0x40u) & ~0xFu;
    float h = 101.46f, head = atan2f(v[1], v[0]);
    MEMF(buf + 0x0u) = pos[0]; MEMF(buf + 0x4u) = pos[1]; MEMF(buf + 0x8u) = pos[2] - h; MEMF(buf + 0xCu) = 1.0f;
    MEMF(buf + 0x10u) = v[0]; MEMF(buf + 0x14u) = v[1]; MEMF(buf + 0x18u) = v[2]; MEMF(buf + 0x1Cu) = 0.0f;
    g_esp = buf;
    g_esp -= 4; MEM32(g_esp) = 0;              /* snap to the ground */
    g_esp -= 4; MEMF(g_esp) = h;
    g_esp -= 4; MEMF(g_esp) = head;
    g_esp -= 4; MEM32(g_esp) = buf + 0x10u;    /* vel */
    g_esp -= 4; MEM32(g_esp) = buf;            /* pos */
    g_esp -= 4; MEM32(g_esp) = 0;              /* return address */
    g_ecx = rider;
    sub_000344A0();
    MEM32(rider + 0x3D4u) = 0xFFFFFFFFu;
    MEM32(rider + 0x3F4u) = 0xFFFFFFFFu;
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
}

/* How far the second collision sphere (R+0x4B0) sits from R+0x170, in cm:
 * about 100-200 when in step. */
static float nn_sphere_off(uint32_t rider)
{
    float dx = MEMF(rider + 0x4B0u) - MEMF(rider + 0x170u), dy = MEMF(rider + 0x4B4u) - MEMF(rider + 0x174u);
    float dz = MEMF(rider + 0x4B8u) - MEMF(rider + 0x178u);
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void nn_dump_hist(uint32_t p, const nn_remote *q)
{
    uint32_t n = q->h_n < 8u ? q->h_n : 8u, j;
    for (j = 0; j < n; j++) {
        uint32_t i = (q->h_n - n + j) & 7u;
        fprintf(stderr, "[NET]     p%u tick %d snap %d: here (%.0f %.0f %.0f) speed %.0f mode %u ev %u"
                " -> put (%.0f %.0f %.0f) mode %u ev %u\n", p, q->h[i].k, q->h[i].best,
                q->h[i].here[0], q->h[i].here[1], q->h[i].here[2], q->h[i].vhere, q->h[i].mode, q->h[i].ev,
                q->h[i].put[0], q->h[i].put[1], q->h[i].put[2], q->h[i].smode, q->h[i].sev);
    }
}

/* A remote player's slot: 1 if the command was written (AI skipped). */
static int nn_take(uint32_t rider, uint32_t pcmd)
{
    uint32_t race, rf, cmd = 0, i, p, n;
    int32_t k, best = -1;
    uint8_t snap[NN_SNAP_SZ];
    int have_cmd = 0, stale, alive;
    nn_remote *q;
    nn_peer *g;
    if (!pcmd || s_r.solo || !s_r.barrier_done || !s_r.remote) return 0;
    race = nn_race_ptr();
    if (!race || race != s_r.race) return 0;
    n = MEM32(race + 0x88u);
    for (p = 0; p < NN_MAXP; p++)
        if ((s_r.remote & NN_BIT(p)) && s_r.slot_of[p] < n && rider == MEM32(race + 0xC4u + 4u * s_r.slot_of[p]))
            break;
    if (p == NN_MAXP) return 0;
    q = &s_r.rp[p];
    g = &s_n.p[p];
    rf = MEM32(race + 0x18u);
    k = (int32_t)(rf - s_r.rf0);
    alive = nn_alive(p);
    if (!alive && !q->lost) {
        q->lost = 1; q->n_lost++;
        fprintf(stderr, "[NET] player %u lost at tick %d: the AI drives slot %u\n", p, k, s_r.slot_of[p]);
        nn_stats("player lost");
    } else if (alive && q->lost) {
        q->lost = 0;
        fprintf(stderr, "[NET] player %u back at tick %d\n", p, k);
    }
    if (q->lost) { q->n_ai++; return 0; }
    nn_lock();
    stale = g->tick_load != s_r.load || g->latest_k < k - 60;
    if (g->tick_load == s_r.load) {
        /* The copy that runs ahead (pacing allows 1 tick) never has the
         * other's tick k yet: use the newest command at or before k (tick k
         * if here, else k-1 ...). "exact" counts tick k or k-1. */
        int32_t j;
        for (j = k; j >= 0 && j > k - (int32_t)NN_NCMD; j--) {
            uint32_t at = (uint32_t)j & (NN_RING - 1);
            if (g->ck[at] == j) { cmd = g->cv[at]; have_cmd = k - j <= 1 ? 1 : 2; break; }
        }
        for (i = 0; i < NN_SNAPS; i++)
            if (g->sk[i] > q->last_snap_k && g->sk[i] <= k && g->sk[i] > best) best = g->sk[i];
        if (best >= 0) memcpy(snap, g->sv[(uint32_t)best % NN_SNAPS], NN_SNAP_SZ);
    }
    nn_unlock();
    if (stale && k > 60) { q->n_ai++; return 0; }  /* no ticks for 1 s (pause, results): AI */
    if (have_cmd) { q->held_cmd = cmd; if (have_cmd == 1) q->n_exact++; else q->n_held++; }
    else { cmd = q->held_cmd; q->n_held++; }
    if (best >= 0 && k - best > s_cfg.extrap) best = -1;
    MEM32(pcmd) = cmd;
    if (!s_cfg.raw_state) {
        /* A reset fade (22) here waits for the owner's respawn: its timer
         * (vis+0x840 state, +8) is held at 0.5 s, while the rider is faded
         * out, so this copy never places the rider at its own respawn point
         * (10-60 m from the owner's: its path progress differs). The owner's
         * drop-in places it (nn_rider_place). After 3 s (owner lost, or it
         * never reset) the fade ends by itself. */
        uint32_t vis = MEM32(rider + 0x58E0u);
        if (MEM32(rider + 0x458u) != 22u) { q->fade_k = 0; q->own22 = 0; }
        else {
            if (!q->fade_k) q->fade_k = k > 0 ? k : 1;
            if (k - q->fade_k <= 180 && vis >= 0x1000u && MEMF(vis + 0x848u) > 0.5f) MEMF(vis + 0x848u) = 0.5f;
        }
    }
    MEMF(rider + 0x15Cu) = 1.0f;
    if (best >= 0) {
        float p0[3], v0[3];
        memcpy(p0, snap + 0x00, 12);
        memcpy(v0, snap + 0x10, 12);
        if (!nn_snap_ok(snap)) {
            uint32_t st[2];
            memcpy(st, snap + 0x50, 8);
            if (q->n_bad++ < 4)
                fprintf(stderr, "[NET] player %u tick %d: snapshot %d rejected (position %g %g %g, velocity %g %g %g, "
                        "mode %u ev %u)\n", p, k, best, p0[0], p0[1], p0[2], v0[0], v0[1], v0[2], st[0], st[1]);
            q->last_snap_k = best;
            best = -1;
        }
    }
    {   /* history: this copy's rider before the write (= after the last update) */
        uint32_t hi = q->h_n++ & 7u;
        float vx = MEMF(rider + 0x180u), vy = MEMF(rider + 0x184u), vz = MEMF(rider + 0x188u);
        q->h[hi].k = k; q->h[hi].best = best;
        for (i = 0; i < 3; i++) q->h[hi].here[i] = q->h[hi].put[i] = MEMF(rider + 0x170u + 4u * i);
        q->h[hi].vhere = sqrtf(vx * vx + vy * vy + vz * vz);
        q->h[hi].mode = q->h[hi].smode = MEM32(rider + 0x454u);
        q->h[hi].ev = q->h[hi].sev = MEM32(rider + 0x458u);
    }
    if (best >= 0) {
        float pos[3], v[3], d2 = 0, err;
        float dt = (float)(k - best) / 60.0f;
        uint32_t sm[2], hi = (q->h_n - 1u) & 7u;
        int fading, drop, hold;
        memcpy(pos, snap + 0x00, 12);
        memcpy(v, snap + 0x10, 12);
        memcpy(sm, snap + 0x50, 8);
        /* this copy fades (22): hold until the owner leaves its own fade
         * (drop: place the rider at the owner's spot), or 0.8 s if the owner
         * never reset (a fall only this copy saw) */
        fading = !s_cfg.raw_state && q->fade_k && MEM32(rider + 0x458u) == 22u;
        if (fading && sm[1] == 22u) q->own22 = 1;
        drop = fading && sm[1] != 22u && (q->own22 || k - q->fade_k > 50);
        hold = fading && !drop;
        for (i = 0; i < 3; i++) {
            float dv;
            pos[i] += v[i] * dt;
            dv = MEMF(rider + 0x170u + 4u * i) - pos[i];
            d2 += dv * dv;
        }
        err = sqrtf(d2);
        for (i = 0; i < 3; i++) q->h[hi].put[i] = pos[i];
        q->h[hi].smode = sm[0]; q->h[hi].sev = sm[1];
        if (drop) {
            /* the respawn itself, not a correction: logged, not counted */
        } else if (err > NN_BLOWUP) {
            /* this copy's rider went wild: the snapshot puts it back */
            if (++q->n_blow <= 4) {
                fprintf(stderr, "[NET] blow-up: player %u tick %d: this copy had the rider %.0f cm from its snapshot "
                        "(race state %u). Last ticks:\n", p, k, err, MEM32(race + 0x1Cu));
                nn_dump_hist(p, q);
            }
        } else if (err > 1000.0f && q->n_big < 12) {
            /* big correction: what each side thinks the rider is doing (mode
             * rider+0x454: 1 air, 2 ground, 4 reset, 5/6 falls; RiderEvent
             * +0x458; +0x448 finish time, < 0 racing) */
            q->n_big++;
            fprintf(stderr, "[NET] big correction: player %u tick %d (snapshot %d) gap %.0f; here (%.0f %.0f %.0f) "
                    "mode %u ev %u fin %d; snapshot (%.0f %.0f %.0f) mode %u ev %u; race state %u\n",
                    p, k, best, err, MEMF(rider + 0x170u), MEMF(rider + 0x174u), MEMF(rider + 0x178u),
                    MEM32(rider + 0x454u), MEM32(rider + 0x458u), (int32_t)MEM32(rider + 0x448u),
                    pos[0], pos[1], pos[2], sm[0], sm[1], MEM32(race + 0x1Cu));
        }
        if (s_cfg.raw_state) {
            memcpy((void *)XBOX_PTR(rider + 0x454u), snap + 0x50, 8);
            memcpy((void *)XBOX_PTR(rider + 0x170u), snap, 0x50);
            for (i = 0; i < 3; i++) MEMF(rider + 0x170u + 4u * i) = pos[i];
            { float so = nn_sphere_off(rider); if (so > q->sph_max) q->sph_max = so; }
        } else {
            /* 1. Move the collision spheres with the correction (the physics
             *    does it for its own moves). During a crash tumble the position
             *    lives in the body (vis+0x5D0) and the crash tick writes it to
             *    R+0x170 each tick: shift the body too.
             * 2. Riding, crouch, take-off, air, landings and the crash (physics
             *    1/2/5, events other than 20/22) change through the game's
             *    setters, so the old state's exit and the new one's enter run.
             *    Written raw, a state never entered keeps stale fields: a
             *    take-off (10) from a crouch (14) that was only written threw
             *    the rider ~30 km. The crash enter (mode 5) builds the tumble
             *    body from the spheres, now in step.
             * 3. A reset (event 22) starts through Rider_RequestReset 0x035450,
             *    so the fade timer starts at 0. Written raw, the stale timer let
             *    this copy respawn at once at its own spot, 10-20 m from the
             *    owner's. The fade is held (top of nn_take) and ends at the
             *    owner's drop-in through Rider_PlaceAt at the owner's spot, so
             *    the rider reappears once, where the owner did. While held, the
             *    state is not written. Get-up (6/20) stays raw: the tumble
             *    enters it by itself.
             * 4. Kinematics last, so an exit's corrections do not stay. */
            uint32_t mode = MEM32(rider + 0x454u), ev = MEM32(rider + 0x458u), vis = MEM32(rider + 0x58E0u);
            int tumbling = mode == 5u, reset_in = sm[1] == 22u && ev != 22u;
            float d[3];
            for (i = 0; i < 3; i++) d[i] = pos[i] - MEMF(rider + 0x170u + 4u * i);
            if (drop) {               /* PlaceAt does not move the spheres: d is from before */
                float f0 = MEMF(rider + 0x478u), from = err;
                nn_rider_place(rider, pos, v);
                q->n_place++;
                if (q->n_place <= 8)
                    fprintf(stderr, "[NET] player %u tick %d: placed at the owner's respawn, %.0f cm from here, after "
                            "%d ticks of fade (owner %s); fade value %.2f -> %.2f, mode %u ev %u\n", p, k, from,
                            k - q->fade_k, q->own22 ? "reset too" : "never reset", f0, MEMF(rider + 0x478u),
                            MEM32(rider + 0x454u), MEM32(rider + 0x458u));
                q->fade_k = 0; q->own22 = 0;
                mode = MEM32(rider + 0x454u); ev = MEM32(rider + 0x458u);
            }
            nn_rider_translate(rider, d);
            if (tumbling && vis >= 0x1000u)
                for (i = 0; i < 3; i++) MEMF(vis + 0x5D0u + 4u * i) += d[i];
            /* kinematics first too: the crash enter reads pos, vel, quaternion */
            memcpy((void *)XBOX_PTR(rider + 0x170u), snap, 0x50);
            for (i = 0; i < 3; i++) MEMF(rider + 0x170u + 4u * i) = pos[i];
            if (reset_in) {
                float h = 101.46f;          /* [0x187C00], what Rider_Tick passes */
                uint32_t hb;
                memcpy(&hb, &h, 4);
                nn_rider_call(sub_00035450, rider, hb);
                q->n_reset++;
                if (q->n_reset <= 8)
                    fprintf(stderr, "[NET] player %u tick %d: reset started here (%s); spheres %.0f cm off\n", p, k,
                            MEM32(rider + 0x458u) == 22u ? "fade" : "refused, written raw", nn_sphere_off(rider));
                if (MEM32(rider + 0x458u) != 22u)       /* refused (finished, no-reset zone) */
                    memcpy((void *)XBOX_PTR(rider + 0x454u), snap + 0x50, 8);
                q->fade_k = k > 0 ? k : 1; q->own22 = 1;
            } else if (hold) {
                /* fading here: the state stays until the owner's drop-in */
            } else if (sm[0] == 4u || sm[0] == 6u || mode == 4u || mode == 6u || sm[1] == 20u || sm[1] == 22u
                       || ev == 20u || ev == 22u || sm[0] < 1u || sm[0] > 6u || sm[1] < 1u || sm[1] > 22u) {
                memcpy((void *)XBOX_PTR(rider + 0x454u), snap + 0x50, 8);
            } else {
                if (sm[0] != mode) nn_rider_call(sub_00021570, rider, sm[0]);
                if (sm[1] != MEM32(rider + 0x458u)) nn_rider_call(sub_0001E590, rider, sm[1]);
            }
            memcpy((void *)XBOX_PTR(rider + 0x170u), snap, 0x50);
            for (i = 0; i < 3; i++) MEMF(rider + 0x170u + 4u * i) = pos[i];
            {
                float so = nn_sphere_off(rider);
                if (so > q->sph_max) q->sph_max = so;
            }
        }
        q->last_snap_k = best;
        q->n_snap++;
        if (k != best) q->n_extrap++;
        if (err <= NN_BLOWUP && !drop) {
            q->err_sum += err; q->err_n++;
            if (err > q->err_max) q->err_max = err;
        }
    }
    return 1;
}

/* Local Player, after the original: send the command (and a snapshot). */
static void nn_player_after(uint32_t rider, uint32_t pcmd)
{
    uint32_t race, rf, ev, i, mode;
    int32_t k;
    nn_tick t;
    int snap;
    if (!pcmd || s_r.solo || !s_r.barrier_done) return;
    race = nn_race_ptr();
    if (!race || race != s_r.race || s_r.human >= MEM32(race + 0x88u)) return;
    if (rider != MEM32(race + 0xC4u + 4u * s_r.human)) return;
    rf = MEM32(race + 0x18u);
    k = (int32_t)(rf - s_r.rf0);
    if (k < 0) return;
    s_r.mycmd[(uint32_t)k & (NN_RING - 1)] = MEM32(pcmd);
    ev = MEM32(rider + 0x458u);
    mode = MEM32(rider + 0x454u);
    /* every `period` ticks, on each RiderEvent change, and every tick while
     * neither in the air (1) nor on the ground (2): falls diverge fast */
    snap = (k % (int32_t)s_cfg.period) == 0 || ev != s_r.last_ev || (mode != 1u && mode != 2u);
    s_r.last_ev = ev;
    memset(&t, 0, sizeof t);
    nn_hdr_set(&t.h, T_TICK, s_r.load);
    t.k = k;
    t.state = (uint8_t)MEM32(race + 0x1Cu);
    for (i = 0; i < NN_NCMD; i++)
        t.cmd[i] = (int32_t)i <= k ? s_r.mycmd[(uint32_t)(k - (int32_t)i) & (NN_RING - 1)] : 0;
    if (snap) {
        t.has_snap = 1;
        t.snap_k = k;
        memcpy(t.snap, (const void *)XBOX_PTR(rider + 0x170u), 0x50);
        memcpy(t.snap + 0x50, (const void *)XBOX_PTR(rider + 0x454u), 8);
        s_r.n_sent_snap++;
        nn_send(&t, sizeof t);
    } else {
        nn_send(&t, NN_TICK_NOSNAP);
    }
    if (k > 0 && k % 1200 == 0) nn_stats("summary");
    if (s_cfg.test_pos && k > 0 && k % 600 == 0) {
        /* test: the same tick on every copy; AI riders should agree (players
         * are corrected by their owner's snapshots anyway) */
        char line[512];
        int o = snprintf(line, sizeof line, "[NET] test pos k=%d:", k);
        uint32_t n = MEM32(race + 0x88u), j;
        for (j = 0; j < n && j < NN_MAXR && o < (int)sizeof line - 48; j++) {
            uint32_t r = MEM32(race + 0xC4u + 4u * j);
            if (r) o += snprintf(line + o, sizeof line - (size_t)o, " s%u %.0f,%.0f,%.0f f%d", j,
                                 MEMF(r + 0x170u), MEMF(r + 0x174u), MEMF(r + 0x178u),
                                 (int)(int32_t)MEM32(r + 0x448u));   /* finish time, -1 racing */
        }
        fprintf(stderr, "%s\n", line);
    }
    for (i = 0; i < (uint32_t)s_cfg.n_test_reset; i++)
        if (k == s_cfg.test_reset[i]) {
            /* test: a reset the other copies cannot see coming (not in the command) */
            float h = 101.46f;
            uint32_t hb;
            memcpy(&hb, &h, 4);
            fprintf(stderr, "[NET] test: my rider resets at tick %d\n", k);
            nn_rider_call(sub_00035450, rider, hb);
        }
}

/* ── Command hooks ── */
static void hook_5BEB0(void)
{
    uint32_t rider = g_ecx, pcmd = MEM32(g_esp + 4u), sv_eax, sv_ecx, sv_edx;
    sv_eax = g_eax; sv_ecx = g_ecx; sv_edx = g_edx;
    nn_before();
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
    g_ecx = rider;
    sub_0005BEB0();
    sv_eax = g_eax; sv_ecx = g_ecx; sv_edx = g_edx;
    nn_player_after(rider, pcmd);
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
}

static void hook_48C40(void)
{
    uint32_t rider = g_ecx, esp0 = g_esp, pcmd = MEM32(g_esp + 4u), sv_eax, sv_ecx, sv_edx;
    sv_eax = g_eax; sv_ecx = g_ecx; sv_edx = g_edx;
    nn_before();
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
    if (nn_take(rider, pcmd)) {
        g_esp = esp0 + 8u;      /* `ret 4`: return address + the argument */
    } else {
        g_ecx = rider;
        sub_00048C40();
    }
}

void (*np_net_lookup(uint32_t xbox_va))(void)
{
    if (!g_np_net_on) return 0;
    if (xbox_va == 0x0005BEB0u) return hook_5BEB0;
    if (xbox_va == 0x00048C40u) return hook_48C40;
    if (xbox_va == 0x000AC9B0u) return hook_AC9B0;
    if (xbox_va == 0x0002E040u) return hook_2E040;
    return 0;
}

/* "name[:port]" -> IPv4 address. 0 on failure. */
static int nn_resolve(const char *spec, int def_port, struct sockaddr_in *out)
{
    char host[128];
    const char *c = strrchr(spec, ':');
    int port = def_port;
    struct addrinfo hints, *res = NULL;
    if (c) { snprintf(host, sizeof host, "%.*s", (int)(c - spec), spec); port = atoi(c + 1); }
    else snprintf(host, sizeof host, "%s", spec);
    if (port <= 0 || port > 65535) return 0;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) || !res) return 0;
    memcpy(out, res->ai_addr, sizeof *out);
    out->sin_port = htons((unsigned short)port);
    freeaddrinfo(res);
    return 1;
}

/* Track packs (alttracks.h) change a course's ground, so every copy needs the
 * same one: declared as a setting, a checksum of the names (0 = no pack). */
static void nn_declare_track_pack(void)
{
    static const char *const k_env[] = { "XBOX_ALTTRACKS", "XBOX_ALTTRACKS_LIFT", "XBOX_ALTTRACKS_LIFTRIDE" };
    uint32_t v = 2166136261u, i;
    for (i = 0; i < 3; i++) {
        const char *t = getenv(k_env[i]);
        char c0 = t ? (char)(t[0] | 0x20) : 0;
        int off = !t || !*t || !strcmp(t, "0") || (c0 == 'o' && (t[1] | 0x20) == 'f' && (t[2] | 0x20) == 'f' && !t[3]);
        if (off && i == 0) { np_net_setting("track pack", 0); return; }
        for (; !off && *t; t++) v = (v ^ (uint8_t)(*t >= 'A' && *t <= 'Z' ? *t + 32 : *t)) * 16777619u;
        v = (v ^ '/') * 16777619u;
    }
    np_net_setting("track pack", v ? v : 1u);
}

/* Starts netplay in mode `e` ("host[:port]", "join", "join:IP[:port]"): the
 * settings from the environment, the socket and the network thread. */
static void nn_start(const char *e)
{
    static int once;
    const char *v;
    struct sockaddr_in a;
    int one = 1;
    uint32_t i;
#ifdef _WIN32
    WSADATA wd;
#endif
    if (!e || !*e || !strcmp(e, "0") || !strcmp(e, "off")) return;
    memset(&s_cfg, 0, sizeof s_cfg);
    memset(&s_n, 0, sizeof s_n);
    memset(&s_r, 0, sizeof s_r);
    s_quit = 0;
    s_cfg.port = NN_PORT;
    if (!strncmp(e, "host", 4)) {
        s_cfg.host = 1;
        if (e[4] == ':') s_cfg.port = atoi(e + 5);
    } else if (!strcmp(e, "join") || !strcmp(e, "join:auto")) {
        s_cfg.discover = 1;
    } else if (!strncmp(e, "join:", 5)) {
        s_cfg.discover = 0;
    } else {
        fprintf(stderr, "[NET] XBOX_NET=%s unknown (host[:port] | join | join:IP[:port]): off\n", e);
        return;
    }
    if (s_cfg.port <= 0 || s_cfg.port > 65535) { fprintf(stderr, "[NET] port %d invalid: off\n", s_cfg.port); return; }
    v = getenv("XBOX_NET_OWN");     s_cfg.own = v && atoi(v) != 0;
    v = getenv("XBOX_NET_TEST_POS"); s_cfg.test_pos = v && atoi(v) != 0;
    v = getenv("XBOX_NET_SLOT");    s_cfg.slot_req = (v && *v) ? (uint32_t)atoi(v) : NN_UNSET;
    v = getenv("XBOX_NET_HZ");      s_cfg.period = (v && atoi(v) > 0 && atoi(v) <= 60) ? 60u / (uint32_t)atoi(v) : 3u;
    v = getenv("XBOX_NET_TIMEOUT"); s_cfg.timeout_ms = 1000.0 * ((v && atof(v) > 0) ? atof(v) : 3.0);
    v = getenv("XBOX_NET_WAIT");    s_cfg.wait_ms = 1000.0 * ((v && atof(v) > 0) ? atof(v) : 120.0);
    v = getenv("XBOX_NET_EXTRAP");  s_cfg.extrap = (v && *v) ? atoi(v) : 10;
    v = getenv("XBOX_NET_RAWSTATE"); s_cfg.raw_state = v && atoi(v) != 0;
    v = getenv("XBOX_NET_TEST_RESET");
    while (v && *v && s_cfg.n_test_reset < 8) {
        s_cfg.test_reset[s_cfg.n_test_reset++] = atoi(v);
        v = strchr(v, ',');
        if (v) v++;
    }
    v = getenv("XBOX_NET_PACE");    s_cfg.pace = (v && *v) ? atoi(v) : 1;
    v = getenv("XBOX_NET_TRACK");   s_cfg.track_req = (v && *v) ? (uint32_t)atoi(v) : NN_UNSET;
    v = getenv("XBOX_NET_ROOM");    snprintf(s_cfg.room, sizeof s_cfg.room, "%s", (v && *v) ? v : "ssx");
    v = getenv("XBOX_NET_PLAYERS"); s_cfg.max_players = (v && atoi(v) >= 2) ? (uint32_t)atoi(v) : 6u;
    if (s_cfg.max_players > 6u) s_cfg.max_players = 6u;     /* riders in a race */
    v = getenv("XBOX_NET_TEST_SET");  /* test: a declared setting, to check refusal */
    if (v && *v) np_net_setting("test", (uint32_t)atoi(v));
    np_net_setting("game version", NN_GAME_VERSION);
    nn_declare_track_pack();

    if (!once) nn_lock_init();
    s_n.my_pid = s_cfg.host ? 0 : -1;
    s_r.my_pid = s_n.my_pid;
    s_r.last_race = -1;
    /* A host's race numbers start at a different hundred each time it starts
     * (4501, 4502 ...): a guest still in the room from before a host restart
     * would take a second "race 1" for the one it already played, and both
     * would wait at the gate. At most 60000: the packets carry 16 bits. */
    if (s_cfg.host) s_r.load = (int)((unsigned long long)time(NULL) % 600u) * 100;
    s_n.setup_load = s_n.seed_seq = s_n.go_load = s_n.my_at4_load = -1;
    s_n.r_setup_load = s_n.r_seed_seq = s_n.r_go_load = s_n.late_load = -1;
    for (i = 0; i < NN_MAXP; i++) nn_peer_reset_race(&s_n.p[i]);
#ifdef _WIN32
    if (WSAStartup(MAKEWORD(2, 2), &wd)) { fprintf(stderr, "[NET] WSAStartup failed: off\n"); return; }
#endif
    v = getenv("XBOX_NET_RELAY");
    if (v && *v) {
        if (!nn_resolve(v, NN_PORT, &s_cfg.relay_addr)) { fprintf(stderr, "[NET] relay %s not found: off\n", v); return; }
        s_cfg.relay = 1;
        s_cfg.discover = 0;
        s_cfg.max_players = 2;
        if (!s_cfg.host) { s_n.p[0].addr = s_cfg.relay_addr; s_n.p[0].used = 1; }
    } else if (!s_cfg.host && !s_cfg.discover) {
        if (!nn_resolve(e + 5, NN_PORT, &s_n.p[0].addr)) { fprintf(stderr, "[NET] %s: address not found: off\n", e + 5); return; }
        s_n.p[0].used = 1;
    }
    s_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_sock == NN_BADSOCK) { fprintf(stderr, "[NET] socket failed (%d; Android: INTERNET permission?): off\n", nn_sock_err()); return; }
    setsockopt(s_sock, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof one);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((unsigned short)(s_cfg.host && !s_cfg.relay ? s_cfg.port : 0));
    if (bind(s_sock, (struct sockaddr *)&a, sizeof a)) {
        fprintf(stderr, "[NET] bind port %d failed (%d): off\n", ntohs(a.sin_port), nn_sock_err());
        nn_sock_close(s_sock); s_sock = NN_BADSOCK;
        return;
    }
    if (s_cfg.host && !s_cfg.relay) nn_mlock_acquire();
    s_thread_live = 1;      /* set here: nn_stop may come before the thread's first instruction */
    if (!nn_thread_start()) {
        fprintf(stderr, "[NET] thread failed: off\n");
        s_thread_live = 0;
        nn_mlock_release();
        nn_sock_close(s_sock); s_sock = NN_BADSOCK;
        return;
    }
    if (!once) atexit(nn_bye);
    once = 1;
    g_np_net_on = 1;
    fprintf(stderr, "[NET] on: %s%s%s, up to %u players, snapshots every %u ticks, lost after %.1f s, wait %.0f s\n",
            s_cfg.host ? "host" : s_cfg.discover ? "guest, looking for a host on the LAN" : "guest -> ",
            (!s_cfg.host && !s_cfg.discover && !s_cfg.relay) ? e + 5 : "",
            s_cfg.relay ? " via relay" : "", s_cfg.max_players, s_cfg.period, s_cfg.timeout_ms / 1000.0,
            s_cfg.wait_ms / 1000.0);
}

/* Stops netplay: tells the others (BYE), ends the network thread, closes
 * the socket. The hooks then pass to the original game once the ICALL cache
 * forgets them (np_net_set_mode). */
static void nn_stop(void)
{
    double t0;
    if (!g_np_net_on) return;
    nn_bye();
    s_quit = 1;
    t0 = nn_now_ms();
    while (s_thread_live && nn_now_ms() - t0 < 1000.0) nn_sleep1();
    if (s_sock != NN_BADSOCK) { nn_sock_close(s_sock); s_sock = NN_BADSOCK; }
    g_np_net_on = 0;
    fprintf(stderr, "[NET] off\n");
}

void np_net_init(void)
{
    nn_start(getenv("XBOX_NET"));
}

int np_net_mode(void)
{
    return !g_np_net_on ? 0 : s_cfg.host ? 1 : 2;
}

int np_net_refused(void)
{
    int r;
    if (!g_np_net_on) return 0;
    nn_lock(); r = s_n.differ; nn_unlock();
    return r;
}

/* recomp_manual.c: this thread's cache of resolved indirect calls. */
void recomp_icall_cache_flush(void);

int np_net_set_mode(int mode)
{
    if (mode < 0 || mode > 2 || mode == np_net_mode()) return np_net_mode();
    nn_stop();
    if (mode) {
        /* an XBOX_NET of the same kind keeps its port or address (join:IP) */
        const char *kind = mode == 1 ? "host" : "join", *e = getenv("XBOX_NET");
        nn_start(e && !strncmp(e, kind, 4) ? e : kind);
    }
    /* the hooks are handed out (or not) from g_np_net_on; a target this
     * thread resolved before must be looked up again */
    recomp_icall_cache_flush();
    return np_net_mode();
}
