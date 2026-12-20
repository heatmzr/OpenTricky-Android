/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_padrumble.h -- controller rumble through Android, one state per pad
 * (OT_PHONE). SDL cannot rumble Bluetooth pads on Android, so
 * ot_phone.c sends the motor levels to PhoneActivity. With one shared state,
 * player 1's rumble shook player 2's pad and player 2's "stop" ended player
 * 1's. This keeps each pad's last levels apart and says when to send.
 */
#ifndef OT_PADRUMBLE_H
#define OT_PADRUMBLE_H

#define OT_PADRUMBLE_PADS 8

/* id: the pad (SDL's joystick instance id); lo, hi: 0..255; now: ms.
 * Returns 1 when this pad's levels should be sent to Android: they changed,
 * or it still rumbles and 4 s have passed (Android gives each one 5 s). */
int ot_padrumble_should_send(int id, int lo, int hi, unsigned now);

/* A pad went away: forget its state. */
void ot_padrumble_forget(int id);

#endif
