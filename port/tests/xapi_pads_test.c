/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * xapi_pads_test.c -- the title's pad calls (port/src/xapi_input_hle.c) reach
 * the host's XInput: a second pad is seen, and rumble goes to the right pad.
 *
 *   gcc -O1 -I port/src port/tests/xapi_pads_test.c -o xapi_pads_test && ./xapi_pads_test
 */
#ifndef XAPI_SRC
#define XAPI_SRC "../src/xapi_input_hle.c"
#endif
#include <windows.h>
#include <xinput.h>
#include XAPI_SRC
static int s_pads = 1, s_left[4], s_right[4], fails;
#define CHECK(c, what) do { if (!(c)) { fails++; printf("FAIL: %s\n", what); } } while (0)
/* the host: pads 0 .. s_pads-1 */
DWORD WINAPI XInputGetState(DWORD i, XINPUT_STATE *s) { memset(s, 0, sizeof *s); return (int)i < s_pads ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI XInputSetState(DWORD i, XINPUT_VIBRATION *v) { if ((int)i >= s_pads) return ERROR_DEVICE_NOT_CONNECTED; s_left[i] = v->wLeftMotorSpeed; s_right[i] = v->wRightMotorSpeed; return ERROR_SUCCESS; }
/* what else the file needs */
__thread uint32_t g_eax, g_ecx, g_edx, g_esp;
__thread uint32_t g_xbox_tib_va;
uint32_t g_xbox_fake_hdr_va;
ptrdiff_t g_xbox_mem_offset;
int g_lowacc_enabled;
void xbox_lowaccess_log(unsigned va, void *ra) { (void)va; (void)ra; }
volatile long g_xbox_log_flusher;
static uint8_t s_mem[0x10000];
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t align) { static uint32_t at = 0x4000; (void)size; (void)align; at += 0x200; return at; }
BOOL controls_sdl_on(void) { return FALSE; }
int d3d8_HostHidden(void) { return 0; }
BOOL controls_fake_enabled(void) { return FALSE; }
BOOL controls_port_present(DWORD p) { (void)p; return FALSE; }
void controls_port_rumble(DWORD p, WORD l, WORD r) { (void)p; (void)l; (void)r; }
BOOL controls_read_pad(DWORD p, ControlsPad *c) { (void)c; return (int)p < s_pads; }
void controls_read_keyboard(ControlsPad *c) { (void)c; }

static uint32_t open_port(uint32_t port) { g_esp = 0x1000; MEM32(0x1004) = XPP_TYPE_GAMEPAD; MEM32(0x1008) = port; sub_00180916(); return g_eax; }
static void rumble(uint32_t h, int l, int r) { g_esp = 0x1000; MEM32(0x1004) = h; MEM32(0x1008) = 0x2000; MEM16(0x2042) = (uint16_t)l; MEM16(0x2044) = (uint16_t)r; sub_00180BFA(); }

int main(void)
{
    uint32_t h0, h1;
    g_xbox_mem_offset = (ptrdiff_t)s_mem;
    Sleep(1100);                    /* an empty port is probed once a second */
    h0 = open_port(0);
    CHECK(h0, "port 1 opens");
    CHECK(!open_port(1), "one pad: port 2 is empty");
    rumble(h0, 30000, 12000);
    CHECK(s_left[0] == 30000 && s_right[0] == 12000, "rumble reaches pad 1");
    s_pads = 2;                     /* a second pad is connected */
    Sleep(1100);
    h1 = open_port(1);
    CHECK(h1, "two pads: port 2 opens");
    CHECK(!open_port(2), "two pads: port 3 is empty");
    rumble(h1, 5000, 6000);
    CHECK(s_left[1] == 5000 && s_right[1] == 6000 && s_left[0] == 30000, "pad 2's rumble goes to pad 2 only");
    rumble(h0, 0, 0);
    CHECK(s_left[0] == 0 && s_left[1] == 5000, "pad 1 stops, pad 2 goes on");
    printf("xapi_pads_test: %s, %d failure(s)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
