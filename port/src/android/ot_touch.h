/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_touch.h -- the phone build's on-screen touch controls (OT_PHONE).
 * See docs/android/TOUCH-CONTROLS.md for the design and its reasons.
 *
 *   ot_touch.c       layout, fingers -> a console pad, the layout editor
 *   ot_touch_draw.c  drawing the overlay with OpenGL ES over the picture
 *   ot_phone.c       the glue: SDL events, the pad merge, haptics (Java)
 */
#ifndef OT_TOUCH_H
#define OT_TOUCH_H

#include <stdint.h>

/* The pad the touch controls hold, in XInput terms (bits XINPUT_GAMEPAD_*). */
typedef struct {
    uint16_t buttons;
    uint8_t  lt, rt;
    int16_t  lx, ly, rx, ry;        /* y up, as XInput */
} OtTouchPad;

/* ── Controls ───────────────────────────────────────────────────────── */
enum {
    TC_STICK, TC_DPAD,
    TC_CROSS, TC_CIRCLE, TC_SQUARE, TC_TRIANGLE,
    TC_L1, TC_R1, TC_L2, TC_R2,
    TC_START, TC_SELECT,
    TC_BACK,            /* menus with their buttons hidden: back (circle) */
    TC_EDIT,
    TC_COUNT
};
enum { TL_RACE, TL_MENU, TL_COUNT };
enum { TA_LEFT, TA_RIGHT, TA_CENTRE };

/* Where a control sits: offsets from an edge of the safe area, in units of
 * the screen's height (so a layout fits any phone of that shape). */
typedef struct {
    uint8_t on;         /* shown in this layout */
    uint8_t ax;         /* TA_*: x measured from the left, right or centre */
    float   ox, oy;     /* x from that edge (centre: + to the right), y up from the bottom */
    float   r;          /* radius */
} OtPlace;

/* What the drawing needs, taken under the lock once a frame. */
typedef struct {
    int   visible;                  /* anything to draw */
    int   layout;                   /* TL_* */
    int   editing;
    int   edit_sel;                 /* the control being edited, -1 none */
    float opacity;                  /* 0.1 .. 1 */
    float cx[TC_COUNT], cy[TC_COUNT], r[TC_COUNT];  /* pixels, y down */
    uint8_t on[TC_COUNT];
    uint8_t held[TC_COUNT];
    float grab_dim;                 /* 1, or less on the ground (grabs do nothing there) */
    float stick_bx, stick_by;       /* the stick's base, pixels (floating) */
    float stick_kx, stick_ky;       /* the knob */
    int   stick_float;
    float jump_charge;              /* 0..1 while Cross is held (the crouch) */
    int   cancel_armed;             /* Cross dragged away: releasing cancels the jump */
    int   dpad_dir;                 /* bits 1 up 2 down 4 left 8 right */
    int   tilt_on;                  /* tilt steering in use */
    int   labels;                   /* button names: 0 PlayStation, 1 Xbox, 2 GameCube */
    float tilt;                     /* -1 .. 1 */
    /* the editor's own buttons */
    int   ed_n;
    struct { float x, y, w, h; const char *label; } ed[12];
    char  ed_msg[64];
} OtTouchView;

/* ot_touch.c */
void ot_touch_init(const char *base_dir);
void ot_touch_screen(int w, int h, int il, int it, int ir, int ib);  /* size, safe insets (px) */
void ot_touch_finger(int down, int up, long long id, float x, float y); /* x, y in 0..1 */
void ot_touch_back(void);                       /* the system Back */
void ot_touch_set_hidden(int hidden);           /* a controller is connected */
void ot_touch_set_context(int race, int on_ground);
/* The race's or replay's pause menu is open: Back is Circle (no, cancel), not Start. */
void ot_touch_set_paused(int paused);
void ot_touch_set_rider_event(int ev);          /* the rider's event state R+0x458 in a race, -1 otherwise */
int  ot_touch_get_pad(OtTouchPad *p);           /* 1 when the touch controls are in use */
void ot_touch_view(OtTouchView *v);
float ot_touch_label_h(float w, float h, const char *s);   /* an editor label's cap height in its box */
int  ot_touch_active(void);
void ot_touch_pad_used(void);                   /* the controller was used: hide again */
void ot_touch_tilt(float deg, int valid);       /* the phone's roll, degrees */
void ot_touch_video_frame(void);                /* a movie frame is shown: hide, tap = skip */
int  ot_touch_tilt_on(void);
int  ot_touch_tilt_set(int on);                 /* on or off at once, and kept in the layout file; 0 = not kept */
float ot_touch_rumble_scale(void);

/* ot_touch_draw.c (the GL thread) */
void ot_touch_draw(const OtTouchView *v, int w, int h);

/* ot_phone.c */
enum { OT_HAPTIC_TICK, OT_HAPTIC_CLICK, OT_HAPTIC_HEAVY, OT_HAPTIC_RISE };
void ot_phone_haptic(int kind);

#endif
