/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * np_check_test.c -- host test of what netplay (port/src/netplay/np_net.c)
 * accepts from the other copies. No game, no network: the real np_net.c on a
 * block of memory in place of the game's, with stand-ins for the title's
 * functions.
 *
 *   gcc -std=gnu11 -O1 -I port/src port/tests/np_check_test.c -lws2_32 -o np_check_test.exe
 *   (Linux: -lm -lpthread)
 *
 *   - a guest takes good race data: the riders, the track and its own place
 *   - it takes the host's track and race mode when only one of them differs
 *   - each bad number in it is refused, and then nothing was written into the
 *     game's memory: the guest keeps its own race
 *   - a guest's own rider (XBOX_NET_OWN): good, bad, good again
 *   - snapshots: good ones pass with the odd words real ones have, bad ones do not
 */
#include "../src/netplay/np_net.c"

/* ---- the stand-ins ---- */
ptrdiff_t g_xbox_mem_offset;
__thread uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_seh_ebp, g_xbox_tib_va;
uint32_t g_xbox_fake_hdr_va;
int g_lowacc_enabled;
void xbox_lowaccess_log(unsigned va, void *ra) { (void)va; (void)ra; }
void recomp_icall_cache_flush(void) {}
void sub_0005BEB0(void) {}
void sub_00048C40(void) {}
void sub_000AC9B0(void) {}
void sub_0002E040(void) {}
void sub_00021570(void) {}
void sub_0001E590(void) {}
void sub_000384C0(void) {}
void sub_00035450(void) {}
void sub_000344A0(void) {}
#ifdef _WIN32
void crashreport_hold(unsigned ms) { (void)ms; }
#endif

static int s_fail, s_checks;
#define CHECK(c) do { s_checks++; if (!(c)) { s_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define MEM_SIZE 0x400000u
static uint8_t *s_mem, *s_before;

static void w32(uint8_t *d, uint32_t off, uint32_t v) { memcpy(d + off, &v, 4); }
static void wf(uint8_t *d, uint32_t off, float v) { memcpy(d + off, &v, 4); }

/* a rider as the game builds it */
static void rider(uint8_t *d, uint32_t place, uint32_t ch, int port)
{
    memset(d, 0, NN_STRIDE);
    w32(d, 0x00, place);
    memcpy(d + 4, "RIDER", 6);
    w32(d, 0x50, ch); w32(d, 0x54, ch);
    d[0x58] = (uint8_t)(ch & 1u);
    w32(d, 0x5C, ch % 3u); w32(d, 0x60, ch * 12u + 11u); w32(d, 0x64, ch * 7u);
    w32(d, 0x68, ch); w32(d, 0x6C, ch); w32(d, 0x70, ch); w32(d, 0x74, ch);
    wf(d, 0x78, 0.7f + 0.025f * (float)ch);
    d[0x7C] = (uint8_t)ch;
    d[0x7D] = (uint8_t)port; d[0x7E] = d[0x7F] = d[0x80] = 0xFF;
    w32(d, 0x94, 3);
}

/* what a host with n riders sends: itself in `human`, guests from the far end */
static void good(nn_setup *s, uint32_t n, uint32_t human, uint32_t first_ch)
{
    uint32_t i, k = n;
    memset(s, 0, sizeof *s);
    nn_hdr_set(&s->h, T_SETUP, 5);
    s->track = 3; s->mode = 2; s->nroster = n; s->human = human;
    s->diff = 1; s->seed9c = 0xDEADBEEFu;
    s->set = s_set;
    s->slot_of[0] = human;
    for (i = 1; i < NN_MAXP; i++) {
        s->slot_of[i] = NN_UNSET;
        if (k && k - 1u == human) k--;
        if (k) s->slot_of[i] = --k;
    }
    for (i = 0; i < n; i++) rider(s->roster + i * NN_STRIDE, i, (first_ch + i) % 12u, i == human ? 0 : -1);
}

/* what the guest picked in its own menus */
static uint32_t s_my_track = 0, s_my_mode = 1;

/* the guest's load with this race data; 1: it races with the host */
static int load(const nn_setup *s)
{
    memset(&s_r, 0, sizeof s_r);
    s_r.last_race = -1;
    s_n.my_pid = 1; s_n.late_load = -1;
    s_n.r_setup = *s; s_n.r_setup_load = s->h.load;
    MEM32(0x001DEC90u) = s_my_track; MEM32(0x001DEC94u) = s_my_mode; MEM32(NN_ROSTER_N) = 2;
    memcpy(s_before, s_mem, MEM_SIZE);
    nn_load_guest();
    return !s_r.solo;
}
static int untouched(void) { return memcmp(s_before, s_mem, MEM_SIZE) == 0; }

static void refused(const nn_setup *s, int line)
{
    int joined = load(s);
    s_checks += 2;
    if (joined) { s_fail++; printf("FAIL line %d: bad race data taken\n", line); }
    if (!untouched()) { s_fail++; printf("FAIL line %d: the game's memory was written\n", line); }
    if (joined) memcpy(s_mem, s_before, MEM_SIZE);
}
#define REFUSED(s) refused(s, __LINE__)

static void test_setup(void)
{
    static const uint32_t wild[] = { 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    static const struct { uint32_t off, first_bad; } num[] = {
        { 0x00, 6 }, { 0x50, 12 }, { 0x54, 12 }, { 0x5C, 3 }, { 0x60, 147 }, { 0x64, 87 }, { 0x68, 13 },
        { 0x6C, 14 }, { 0x70, 13 }, { 0x74, 12 },
    };
    nn_setup s;
    uint32_t n, h, c, i, j;
    for (n = 2; n <= 6; n++)
        for (h = 0; h < n; h++)
            for (c = 0; c < 12; c++) {
                uint32_t me;
                good(&s, n, h, c);
                me = s.slot_of[1];
                CHECK(load(&s));
                CHECK(MEM32(NN_ROSTER_N) == n && MEM32(0x001DEC90u) == 3u && MEM32(0x001DEC94u) == 2u);
                CHECK(s_r.human == me && MEM8(NN_ROSTER_VA + me * NN_STRIDE + 0x7Du) == 0);
                CHECK(MEM8(NN_ROSTER_VA + h * NN_STRIDE + 0x7Du) == 0xFF);
                for (i = 0; i < n; i++) CHECK(MEM32(NN_ROSTER_VA + i * NN_STRIDE + 0x50u) == (c + i) % 12u);
                /* the game's next numbers: only the ones meant */
                CHECK(memcmp(s_mem + NN_ROSTER_VA + n * NN_STRIDE, s_before + NN_ROSTER_VA + n * NN_STRIDE,
                             (6u - n) * NN_STRIDE) == 0);
                memcpy(s_mem, s_before, MEM_SIZE);
            }
    /* every track and mode a race can have */
    for (i = 0; i <= 11; i++) { good(&s, 6, 0, 0); s.track = i; CHECK(load(&s)); memcpy(s_mem, s_before, MEM_SIZE); }
    for (i = 1; i <= 7; i++) if (i != 6) { good(&s, 6, 0, 0); s.mode = i; CHECK(load(&s)); memcpy(s_mem, s_before, MEM_SIZE); }
    /* every track and mode the guest may have picked against the host's:
     * same track and another mode, another track and the same mode, both */
    for (s_my_track = 2; s_my_track <= 3; s_my_track++)
        for (s_my_mode = 1; s_my_mode <= 7; s_my_mode++)
            for (i = 1; i <= 7; i++) {
                if (i == 6) continue;
                good(&s, 6, 0, 0); s.mode = i;
                CHECK(load(&s));
                CHECK(MEM32(0x001DEC90u) == s.track && MEM32(0x001DEC94u) == i);
                memcpy(s_mem, s_before, MEM_SIZE);
            }
    /* refused: the guest keeps the mode it picked too */
    s_my_track = 3; s_my_mode = 5;
    good(&s, 6, 0, 0); s.nroster = 7; REFUSED(&s);
    CHECK(MEM32(0x001DEC90u) == 3u && MEM32(0x001DEC94u) == 5u);
    s_my_track = 0; s_my_mode = 1;
    /* the numbers of the race */
    good(&s, 6, 0, 0); s.track = 12; REFUSED(&s);
    good(&s, 6, 0, 0); s.mode = 0; REFUSED(&s);
    good(&s, 6, 0, 0); s.mode = 6; REFUSED(&s);
    good(&s, 6, 0, 0); s.mode = 8; REFUSED(&s);
    for (i = 0; i <= 1; i++) { good(&s, 6, 0, 0); s.nroster = i; REFUSED(&s); }
    for (i = 7; i <= 17; i++) { good(&s, 6, 0, 0); s.nroster = i; REFUSED(&s); }
    good(&s, 2, 0, 0); s.human = s.slot_of[0] = 2; REFUSED(&s);
    good(&s, 6, 0, 0); s.slot_of[0] = 1; REFUSED(&s);
    good(&s, 6, 0, 0); s.slot_of[1] = NN_UNSET; REFUSED(&s);
    good(&s, 6, 0, 0); s.slot_of[1] = 0; REFUSED(&s);
    good(&s, 6, 0, 0); s.slot_of[2] = s.slot_of[1]; REFUSED(&s);
    good(&s, 6, 0, 0); s.slot_of[7] = 6; REFUSED(&s);
    for (j = 0; j < 3; j++) {
        good(&s, 6, 0, 0); s.track = wild[j]; REFUSED(&s);
        good(&s, 6, 0, 0); s.mode = wild[j]; REFUSED(&s);
        good(&s, 6, 0, 0); s.nroster = wild[j]; REFUSED(&s);
        good(&s, 6, 0, 0); s.human = s.slot_of[0] = wild[j]; REFUSED(&s);
        good(&s, 6, 0, 0); s.slot_of[1] = wild[j]; REFUSED(&s);
    }
    /* each number of each rider */
    for (i = 0; i < 6; i++) {
        uint8_t *d = s.roster + i * NN_STRIDE;
        for (c = 0; c < sizeof num / sizeof num[0]; c++) {
            good(&s, 6, 2, 0); w32(d, num[c].off, num[c].first_bad); REFUSED(&s);
            for (j = 0; j < 3; j++) { good(&s, 6, 2, 0); w32(d, num[c].off, wild[j]); REFUSED(&s); }
        }
        good(&s, 6, 2, 0); d[0x58] = 2; REFUSED(&s);
        good(&s, 6, 2, 0); d[0x7C] = 13; REFUSED(&s);
        good(&s, 6, 2, 0); w32(d, 0x78, 0x7FC00000u); REFUSED(&s);
        if (i != 2) { good(&s, 6, 2, 0); d[0x7D] = 0; REFUSED(&s); good(&s, 6, 2, 0); d[0x7D] = 0x7F; REFUSED(&s); }
    }
    /* riders past the count are not looked at */
    good(&s, 2, 0, 0); memset(s.roster + 2 * NN_STRIDE, 0xFF, 4 * NN_STRIDE);
    CHECK(load(&s)); memcpy(s_mem, s_before, MEM_SIZE);
    /* a name with no end does not run into the stats */
    good(&s, 6, 0, 0); memset(s.roster + 4, 'A', 0x1A);
    CHECK(load(&s)); CHECK(MEM8(NN_ROSTER_VA + 0x0Cu) == 'A' && MEM8(NN_ROSTER_VA + 0x0Du) == 0 && MEM8(NN_ROSTER_VA + 0x0Eu) == 'A');
    memcpy(s_mem, s_before, MEM_SIZE);
}

static void test_look(void)
{
    static nn_peer g;
    uint8_t d[NN_STRIDE];
    uint32_t at = 0x300000u, v, i;
    /* the three cheat riders: the last entries of the game's tables */
    static const uint32_t cheat[3][8] = {   /* +54 +60 +64 +68 +6C +70, size, +7C */
        { 1, 145, 84, 12, 12, 12, 0x3F4CCCCDu, 12 }, { 3, 144, 85, 3, 3, 3, 0x3F400000u, 12 },
        { 3, 146, 86, 1, 13, 1, 0x3F333333u, 12 } };
    for (i = 0; i < 3; i++) {
        rider(d, 0, 3, 0);
        w32(d, 0x54, cheat[i][0]); w32(d, 0x60, cheat[i][1]); w32(d, 0x64, cheat[i][2]); w32(d, 0x68, cheat[i][3]);
        w32(d, 0x6C, cheat[i][4]); w32(d, 0x70, cheat[i][5]); w32(d, 0x78, cheat[i][6]); d[0x7C] = (uint8_t)cheat[i][7];
        CHECK(!nn_look_bad(d, &v));
    }
    rider(d, 0, 4, 0);
    memset(d, 0xAB, 4);
    memset(d + 4, 0xC1, 10);
    nn_take_look_locked(&g, 1, d);
    CHECK(g.look_ok == 1 && strlen((char *)g.look + 4) == 9);
    memset(s_mem + at, 0x55, NN_STRIDE);
    MEM8(0x001B53F0u + 4u * 0x38u + 0x20u) = 77;
    nn_put_look(at, g.look);
    CHECK(MEM32(at) == 0x55555555u);                    /* the place in the results stays the host's */
    CHECK(MEM8(at + 0x1Eu) == 77);                      /* the speed rating is this copy's */
    CHECK(MEM8(at + 0x20u) == 0x55 && MEM8(at + 0x4Fu) == 0x55 && MEM8(at + 0x7Du) == 0x55);
    CHECK(memcmp(s_mem + at + 0x5C, d + 0x5C, 0x21) == 0);
    w32(d, 0x60, 147);
    nn_take_look_locked(&g, 1, d); CHECK(g.look_ok == -1);
    w32(d, 0x60, 3);
    nn_take_look_locked(&g, 1, d); CHECK(g.look_ok == 1);
}

static void snap(uint8_t *s)
{
    memset(s, 0, NN_SNAP_SZ);
    wf(s, 0x00, -120000.0f); wf(s, 0x04, 45000.0f); wf(s, 0x08, -9000.0f);
    wf(s, 0x10, 2500.0f); wf(s, 0x14, -800.0f);
    wf(s, 0x30, 1.0f); wf(s, 0x40, 1.0f);
    w32(s, 0x50, 2); w32(s, 0x54, 3);
}

static void test_snap(void)
{
    static const uint32_t num[] = { 0x00, 0x04, 0x08, 0x10, 0x14, 0x18, 0x24, 0x28, 0x30, 0x34, 0x38, 0x3C, 0x40, 0x44, 0x48 };
    static const uint32_t bad[] = { 0x7FC00000u, 0xFFFFFFFFu, 0x7F800000u, 0xFF800000u, 0x7F7FFFFFu };
    static const uint32_t any[] = { 0x0C, 0x1C, 0x20, 0x2C, 0x4C };     /* no plain numbers there */
    uint8_t s[NN_SNAP_SZ];
    uint32_t i, j;
    for (i = 0; i <= 6; i++) for (j = 0; j <= 22; j++) { snap(s); w32(s, 0x50, i); w32(s, 0x54, j); CHECK(nn_snap_ok(s)); }
    for (i = 0; i < sizeof any / sizeof any[0]; i++) { snap(s); w32(s, any[i], 0xFFFFFFFFu); CHECK(nn_snap_ok(s)); }
    for (i = 0; i < sizeof num / sizeof num[0]; i++)
        for (j = 0; j < sizeof bad / sizeof bad[0]; j++) { snap(s); w32(s, num[i], bad[j]); CHECK(!nn_snap_ok(s)); }
    snap(s); w32(s, 0x50, 7); CHECK(!nn_snap_ok(s));
    snap(s); w32(s, 0x54, 23); CHECK(!nn_snap_ok(s));
    snap(s); w32(s, 0x50, 0xFFFFFFFFu); CHECK(!nn_snap_ok(s));
}

int main(void)
{
    s_mem = calloc(1, MEM_SIZE); s_before = malloc(MEM_SIZE);
    if (!s_mem || !s_before) return 2;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)s_mem;
    nn_lock_init();
    s_cfg.wait_ms = 100; s_cfg.timeout_ms = 100;
    nn_settings_capture();
    test_setup();
    test_look();
    test_snap();
    printf("np_check_test: %d checks, %d failed\n", s_checks, s_fail);
    return s_fail != 0;
}
