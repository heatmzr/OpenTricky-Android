/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/* ot_tapmenu.h -- tap the menus directly (OT_PHONE); see ot_tapmenu.c and
 * docs/android/TAP-MENUS.md. Both are called under ot_touch.c's lock. */
#ifndef OT_TAPMENU_H
#define OT_TAPMENU_H

#include <stdint.h>

/* A short tap in the menus that hit no control: x, y in screen pixels.
 * 1 = taken (it is matched against the menu on the game's thread). */
int ot_tapmenu_tap(float x, float y, int sw, int sh);

/* A quick sideways swipe in the menus that started on no control:
 * dir -1 = to the left, 1 = to the right. Steps a carousel. */
int ot_tapmenu_swipe(int dir);

/* The buttons the burst holds now (XINPUT_GAMEPAD_*), from ot_touch_get_pad
 * on the game's thread, menus only. */
uint16_t ot_tapmenu_pad(uint32_t now_ms);

/* Once a frame, before it is shown (from ot_touch_screen): presses last
 * a few frames, whatever the frame rate. */
void ot_tapmenu_frame(void);

/* 1 when the screen on now is one taps fully handle (a tested menu screen
 * with at least one item), 0 otherwise (loading, racing, untested screens).
 * Cheap: cached by ot_tapmenu_frame every 8th frame. For hiding the menu
 * buttons (ot_touch.c, OT_TOUCH_MENU_BUTTONS=auto). */
int ot_tapmenu_screen_ready(void);

/* 1 when the screen on now shows "previous (circle)" in its button legend,
 * i.e. circle is Back there (any menu screen; the title has none). Same
 * cache as ot_tapmenu_screen_ready. */
int ot_tapmenu_screen_has_back(void);

/* 1 while an in-race menu that takes taps is up (the after-race record-name
 * keyboard), for ot_phone.c to switch the overlay to the menu layout.
 * Cached like ot_tapmenu_screen_ready. Untested: 1 only where every screen
 * is open (OT_TAPMENU=all or the probe's tapmenu_all); else always 0. */
int ot_tapmenu_race_menu_up(void);

/* 1 if a tap at screen pixel (x, y) would reach a menu item, a legend word or
 * a race-menu row now (the same mapping as ot_tapmenu_tap). For ot_touch.c:
 * the item wins over an on-screen button near it. Boxes cached every
 * 8th frame by ot_tapmenu_frame; no guest memory is read here. */
int ot_tapmenu_on_item(float x, float y, int sw, int sh);

/* ── A pointer (the Quest's controllers; quest/ot_vr_point.h) ──────────
 * Places are in the menus' own 640 x 480 space. All on the game's thread, or
 * under one lock with ot_tapmenu_pad. On the Quest everything here is off
 * unless OT_VR_POINT=1 is set ("all": the untested screens too), and
 * ot_tapmenu_frame must be called once per shown game frame. */
enum {
    OT_TMP_HOVER = 1,       /* resting there: marks a list row or a key, no more */
    OT_TMP_CLICK = 2,       /* the trigger: marks and chooses; a value row is set */
    OT_TMP_DRAG  = 3        /* moved with the trigger held: a bar follows */
};
void ot_tapmenu_point(float mx, float my, int kind);

/* Drops the job under way and all that waits (the stick was used). */
void ot_tapmenu_cancel(void);

/* 1 while a screen is up that can be pointed at. Cached, as above. */
int ot_tapmenu_can_point(void);

/* 1 if there is something to choose at that place. Cached, as above. */
int ot_tapmenu_on_item_at(float mx, float my);

#endif
