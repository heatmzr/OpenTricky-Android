<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->
# The touch guide (phone and tablet)

Two small helps for someone who has never used the touch controls. **Off by default**. Seen working on the
Android Emulator (2026-12-22, before the pause menu took taps): the four pages and all four hints, each on its own screen and gone from the next.
Not on a phone in hand yet. The moves themselves are taught by
the game's own Trick Tutorial.

Switch it in the game's **Options → Extras → Controls guide**: *Off*, *Once*, *Every start* or *Hints only*. It
takes effect at once; the pages come up the next time you are on Select Mode. The same choice as a line in
`SSX Tricky env.txt` (a line there wins over the menu):

| Options → Extras | `OT_TOUCH_GUIDE` in `SSX Tricky env.txt` | Pages | Hints |
|---|---|---|---|
| Off | `0` or not set | no | no |
| Once | `1` | once, then never again | yes |
| Every start | `again` | once every start | yes |
| Hints only | `hints` | no | yes |

**The pages** are four still screens over Select Mode: how to hold the phone, steering, jumping and grabbing, and
the extras (cancel a jump, shove, reset, moving the buttons). A tap turns the page. SKIP, top right, or the system
Back closes them. While they are up, no touch reaches the game. They stay away while a controller is in use, over a
video, and over the layout editor. A file `touch_guide_seen` in the game's files folder remembers that they were
shown; delete it to see them again.

**The hints** are one line at the top of the screen, where the game waits for a button but doesn't say which, or
says too little:

| Screen | Hint |
|---|---|
| the fly-over before a race | PRESS X TO SKIP |
| the pre-race info page, the Uber card | PRESS X TO CONTINUE |
| the pause menu's first page (○ does nothing there) | CHOOSE CONTINUE TO GO BACK TO THE RACE |
| Options | TAP LEFT OR RIGHT OF A VALUE TO CHANGE IT |

With Xbox or GameCube names on the touch buttons, X becomes A.

The guide only explains. It reads the game's memory, never writes to it, and presses nothing.

Code: `port/src/ot_guide_pages.c` holds the words, the layout and the hints. It has no platform code and also
carries a set of pages for the Quest's Touch controllers, so both show the same guide. `port/src/android/ot_guide.c`
decides when to show them on a phone; it is called from `ot_phone.c`, `ot_touch.c` and `ot_touch_draw.c`. The PC
test is `port/android/tests/test_guide.c`.
