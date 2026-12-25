# Tapping the menus directly (phone build)

Status (2026-12-18): **list menus, the carousels (mode, character) and the
on-screen button legend (select / previous / options) respond to taps, and
carousels to sideways swipes**, on the Android Emulator. The course select
is a carousel of the same kind but was not reached on the emulator (see
"Tested"). Points screens and the name-entry keyboard are
not done (see "Not done"). Phone only (`OT_PHONE`); nothing here changes the
Quest, Windows or Switch builds.

**Only screens tested on a device take taps** (a wrong press would confuse
more than no tap support).
The list is `k_tested` in `ot_tapmenu.c`, by the page's vtable: today the
title (`0x199498`), Select Mode (`0x1993B8`), Character Select
(`0x1985D0`), and from a Galaxy S26 log (2026-12-19), where each did the
right thing: course select (`0x198438`), the setup lists `0x198198`,
`0x1983C8`, `0x199428`, and DVD Content (`0x199348`). Next to check: `0x198208` (the screen
after Character Select, probably Setup Character) and the course select
`0x198438` (from the decomp notes).
For the phone's menu buttons (ot_touch.c): `ot_tapmenu_screen_ready()` (the
screen on now is tested and has items) and `ot_tapmenu_screen_has_back()`
(its legend shows "previous ○"; the title has none), cached every 8th frame.
With `OT_TAPMENU_PROBE=1`, a file `tapmenu_all` in the files folder opens
every screen live, for testing. On any other screen a tap or
swipe is ignored and the log says `[tapmenu] page ... (vtable ...) not
tested: tap ignored`, which gives the vtable to add after testing.
`OT_TAPMENU=all` in the env file opens every screen, for testing.

Code: `port/src/android/ot_tapmenu.c` (all of it), three small hooks in
`port/src/android/ot_touch.c`, and one line in `port/posix.cmake` (the
phone-only source list). Turn it off with `OT_TAPMENU=0` in `SSX Tricky
env.txt` (`OT_TAPMENU=all`: every screen, for testing).

| What the player does | What happens | State |
|---|---|---|
| tap a list item | the selection moves there; a second tap chooses it | done |
| tap the left / right part of a carousel (mode, character, course) | one step that way | done |
| swipe a carousel sideways | one step: a swipe to the left brings the next item in from the right (→) | done |
| tap the middle of a carousel (its name) | choose it (✕) | done |
| tap "select ✕ / previous ○ / options □" at the bottom right | that button | done |
| tap + / − or the arrows (points to spend) | ← / → on that row | not done |
| tap a key on the name-entry keyboard | the cursor moves there (D-pad, the short way round), then ✕ types it | built, not yet tested: off unless every screen is open (page `0x1984A8` is not in `k_tested`) |

The D-pad and buttons still work as before: a tap's presses are OR'd into
the overlay's pad, and a tap on a control (D-pad, ✕ ○ □ △, Start...) is never
taken as a menu tap.

## How a tap becomes input

Two ways were considered:

- **(a) write the selection** straight into the game's memory. Instant, but
  the game also plays a sound, starts an animation and refreshes the screen
  when *it* moves the selection. Writing the number alone skips all of that
  and can leave the picture out of step. Not used.
- **(b) a short burst of D-pad presses, then ✕**, through the overlay's own
  pad: the game moves the selection itself, one step per press, with its own
  sound and limits. Slower (a few frames per step) but cannot put the game in
  a state it could not reach with a pad. **Used.**

The flow:

1. `ot_touch.c` sees a finger lifted that started on no control, with the
   menu layout up and the layout editor closed. A short tap (under 600 ms,
   moved under 5 % of the screen) goes to `ot_tapmenu_tap`; a quick sideways
   swipe (under 800 ms, more than 8 % of the screen across and 1.5× more
   across than down) goes to `ot_tapmenu_swipe`. Both only record it.
2. On the game's thread, at the next pad read (`ot_touch_get_pad` →
   `ot_tapmenu_pad`), the tap is matched against the menu on top (below),
   and a small job starts:
   - **move**: hold ↓ or ↑ until the game's current item changes, release,
     repeat until it is the tapped one;
   - **step**: hold ← or → until the current item changes, once;
   - **press**: hold one button (✕, ○, □).
   Each press and each release lasts at least 3 pad reads, 2 shown frames and
   80 ms (a button: 6 reads, 4 frames, 250 ms), so the game sees every edge
   even at a few frames a second (frames are counted by `ot_touch_screen`,
   once per shown frame). A move or step stops when the page on top changes;
   a button press always runs its full length. A job is given up after 4 s
   (move), 1.5 s (step) or 3 s (press), or when a new tap comes. A swipe is
   matched only against a carousel; elsewhere it does nothing.
3. A light haptic tick confirms the tap was understood.

Taps that match nothing (the 3D scene, the title art) do nothing.

## Reading the menu on top

Found by static analysis of the game, then confirmed with guest-memory dumps
and diffs on the emulator (`OT_TAPMENU_PROBE=1`, below). Addresses are the
game's (guest) virtual addresses.

```
app   = [0x1E3C7C]
ui    = [app + 4]
end   = [ui + 0xC0]          page stack end marker (vtable 0x196568)
page  = [end + 8]            the page on top (= a sentinel, vtable 0x196568, when the stack is empty)
list  = [page + 0x28]        its list widget (children at page+0x28..+0x44; +0x34 too)
```

The **list widget** (vtable `0x197C80`): `+0xD4` its page; its items are a
chain from `[+0x108]` up to the marker at `+0x10C`; **`+0x120` = the current
item**.

An **item** (text widget, vtable `0x199BB0`): `+0x04` id (not the row number),
`+0x08` previous, `+0x0C` next, byte `+0x10` = 1 when selected, `+0x24` = 1
when highlighted, **`+0x70`/`+0x74` = x, y of its text's top-left** in the
menus' 640×480 space, `+0xD4` its page.

The **button legend** (vtable `0x197908`, items vtable `0x197FD0`, x = 595):
item `+0x04` is the button (`2` select ✕, `8` previous ○, `0x2000` options
□); the item's y sits a little above its drawn text.

When every item has the same y the list is a **carousel** (Select Mode:
World Circuit / Single Event / Freestyle; Character Select: 12 riders; the
course select). Otherwise it is a vertical list (title: Start Game / DVD
Content; Select Event: Freeride / Trick Tutorial...).

A tap in screen pixels is mapped to the 640×480 menu space as measured on
the emulator: the 4:3 frame is screen-height tall and centred, and the menus
fill 90.625 % of it, centred:

```
screen_x = frame_x0 + frame_w · (0.046875 + 0.90625 · x / 640)
screen_y = screen_h · (0.046875 + 0.90625 · y / 480)
```

Matching: legend first (a box from 110 px left of the item to 30 px right,
4 px above to 20 px below); then for a carousel, a tap below y = 380 is
ignored. On the name row (up to 45 px below the items' y, the row with the
arrows), x < 250 steps left, x > 390 steps right and between them chooses.
Below that, on the big picture, only the far edges step (x < 90 or x > 550,
; on Character Select the side zones are wider and slant with the stage's perspective (the middle runs from x 205–435 at the top to 160–480 at the feet), so a tap
on the rider standing left or right of the centre steps to that rider) and
the rest chooses: a tap on the picture
must never step. For a
vertical list, each row runs from 6 px above its text to the next row's
(30 px for the last), and a tap on the current row chooses it.

A page slides in from above when it opens: its rows start far up the screen
(seen at y -355 and -190) and then stop. In that time the name row's band is
in the wrong place, and a tap on a carousel's arrow counted as a tap on the
picture and pressed ✕. So a tap on a carousel waits until the row has stood
still for two shown frames; after 1.5 s, or if the page changes, it is
dropped.

### The older menu-screen class (not used, kept for reference)

Static analysis first found a menu-screen base class (vtable `0x19D2A8`,
constructor `0x0E5160`; `+0x644` row count, `+0x648` selected row, `+0x28`
column, `+0x2C` wrap flag, `+0x650` its widget page; vtable slots `+0x08` pad
edges, `+0xCC` refresh row, `+0xD8`/`+0xDC` next/previous row (`0x0E4410` /
`0x0E4440`), `+0xE4`/`+0xE8` next/previous column, `+0xF0` back). Nine classes
use it (Save/Load `0x198C40`, `0x19D2A8`, `0x19C190`, `0x19C780`, `0x19C8D0`,
`0x19CA20`, `0x19CBA0`, `0x19CDC0`, `0x19D520`). The front-end menus seen on
the emulator are all drawn by the generic widget pages above, which give the
item positions too, so the feature reads those instead.

## Tested (Android Emulator, 2340×1080, phone build)

| Screen | Tap | Result |
|---|---|---|
| Title | DVD Content, then Start Game | selection moved each time |
| Title | Start Game again | chosen: Select Mode |
| Select Mode (carousel) | right arrow, left arrow | one step each way |
| Select Mode | "previous ○" in the legend | back to the title |
| Character Select (carousel, 12) | left part, right part | one step each way (Eddie → Brodi → Eddie) |
| Character Select | swipe left | next rider (Eddie → Elise) |
| Character Select | tap the rider's name | chosen: Setup Character |
| Course select | tap / swipe | **not reached**: see below |
| all of the above | D-pad and ✕ ○ on the overlay | still work |

The emulator ran the game at 1–5 frames a second (other builds were running
on the laptop), and each screen change took 30–60 s. At that rate a 250 ms
press was sometimes missed, which is why presses now also count shown
frames; a real phone runs far faster, so this only adds margin there. The
course select comes after Setup Character and was not reached before the
emulator test ended. It is expected to be a list
widget carousel like Select Mode and Character Select (all items on one
row), in which case taps and swipes already work there; to confirm on a
device. If it is drawn differently (a 3D mountain without a list widget),
taps there match nothing and do nothing.

## Not done, and risks

- **Points screens** (+ / − or arrows on a row) and the **name-entry
  keyboard**: not reached on the emulator in this round (it boots in about
  4 minutes and runs at a few frames a second). The same reading should cover
  them if they are list widgets: a row's + / − would be ← / → after moving to
  the row, and a keyboard key a move in two directions. To do: dump each
  screen with the probe, check their widget vtables and item layout.
- **Screens not built from list widgets** (in-race pause menu, results) were
  not checked; a tap there matches nothing and does nothing.
- **The screen mapping** assumes the menus are drawn in a full-height,
  centred 4:3 frame. If the menu frame changes (the "full-width menus" work),
  the mapping in `ot_tapmenu_tap` must follow it.
- **Carousel order**: the step is ← / →, so whatever the game does with
  those keys is what happens; item index order is not left-to-right.
- During a screen change the old page can stay on top for a while (seconds
  on the emulator); a tap then acts on the old page. Harmless while the game
  is loading (it reads no pad), but a fast double tap could act twice.
- A step is held until the game takes it; at very low frame rates a long
  hold could in theory repeat a carousel step. Not seen.

## The research probe

`OT_TAPMENU_PROBE=1` in the env file starts a thread (15 s after launch) that
watches for a file `tapmenu_dump` in the game's files folder; its content is a
word, and the probe writes the 64 MB of guest memory to `tapmenu_<word>.bin`
next to it. Dump, press one button, dump again, and diff. Off by default.

## Later, maybe: other builds

- **Switch**: the Switch code in this tree has no touch input today. The
  menu-reading part of this work is not phone-specific and could serve its
  handheld touchscreen later (and could be offered to that project once ours
  is done).
- **VR (Quest)**: see below.

## Steering the menus with a VR controller stick (for the Quest build)

The same reading gives, for the page on top: its items, the current one, and
whether the list is vertical or a carousel. That lets a stick (or a laser
pointer) drive the menus in ways that feel more direct than the D-pad:

- **Stick = D-pad, done right.** Today a stick tilt is a D-pad press. With the
  list known, a vertical tilt can move one row per flick (repeat while held,
  faster after 400 ms), and a horizontal tilt on a carousel one step, with no
  mixups between the axes: up/down on a carousel and left/right on a vertical
  list do nothing (or move to the legend).
- **Pointing.** A controller ray hitting the menu quad gives a point in the
  640×480 menu space (the quad's UV × 640, 480); the same matching as a tap
  picks the item: highlight it (a move job) on hover, and choose it on trigger.
  That is the "tap" of VR.
- **Legend.** The legend's buttons can be pointed at too, so Back is always
  where the player sees it.
- How: the Quest build would call the same reader (top page, list, items,
  current) and the same move / step / press jobs, fed from its controller code
  instead of touch. The reader and jobs are in `ot_tapmenu.c` and need only
  guest memory; they could move to a shared file used by both builds, behind
  their own defines, when the VR build needs it.

## The name-entry keyboard (built, untested)

From our research notes, not published here: the page `f3stusrname`
(vtable `0x1984A8`) holds the widget `f3namEntry` (vtable `0x199630`) in one
of its child slots. It has 3 rows × 14 keys: A–Z, 0–9, space, `!`, `(`, `)`,
delete and END (index 41). The cursor is at `kb+0xF0`. The keys are drawn from
the origin `kb+0x70`/`kb+0x74`, 30 × 25 apart, times the scale at `kb+0xF8`.
The D-pad wraps on every side.

A tap picks the key under it; the last row's END reaches 2 keys further
right. The job holds the D-pad one key at a time the short way round, until
the cursor (`kb+0xF0`) is on that key, then presses ✕. A tap on the key the
cursor is already on types it at once. The keyboard is matched before the
lists, because the page also has a one-item "User Name" list.

To check on a device: where the keys are drawn relative to the origin (the
hit box assumes the origin is the top-left of the first key), how wide END
is, and that the overlay's pad is the one the keyboard listens to.

## The after-race record-name keyboard (built, untested)

The keyboard shown after a race is not a front-end page. It is a
race overlay panel (from the same notes):
`om = [[[0x1E3C7C]+0x72C]+0x38]` (vtable `0x19CB24`), panel `P = [om+0x18]`
(vtable `0x19C4E0`, and `0x19C528` at `P-0x110`). It is open while `P+0x10` is
set. It has the same 3 × 14 keys. The cursor row is at `P-0xC4` and the
column at `P-0xC0`. Keys are centred at x = 166 + 23·col, with their tops at
y = 316 + 22·row, in 640 × 480. It takes only new presses, from the pad of
the player who set the record. Its D-pad wraps, and ✕ types the key.

`ot_tapmenu_race_menu_up()` is 1 while it is open, so `ot_phone.c` can switch
the overlay to the menu layout; taps then reach `ot_tapmenu_tap`. A tap is
matched against this keyboard first, before any page. It then works like the
front-end keyboard: D-pad steps the short way round, watching the cursor,
then ✕. Untested, so both the flag and the taps are live only where every
screen is open. To check on a device: whether the menus' 90.625 % safe-area
mapping also holds in a race, whether the keys' anchor is right, and that
the pointer chain is invalid once the race is left.

## The points screen (built, untested)

The points screen shows up in circuit modes after a race with points to
spend. Like the record keyboard, it is a race overlay panel and not an FE
page (from the same notes):
- panel `P = [om+0x4C]`, with vtable `0x19C738`;
- open while `P+0x10` is set;
- cursor row at `P-0x10`;
- editing while `P-0x20` is 0 and no save prompt (`P+0x320`) is up.

Rows (EDGING, SPEED, STABILITY, TRICKS) sit at y = 270 + 19·i in 640 × 480.
What a tap on a row does depends on x:
- the ◀ area (x 145–198) refunds a point (←);
- the ▶ area (x 435–525, which covers the "n/m") spends one (→);
- anywhere else only moves the cursor there.

The cursor moves with ↑/↓ the short way round, watching `P-0x10`. Then one
← or → is held for a press's length. A press the game refuses (no points
left, at the max or the floor) does nothing.

The save prompt ("save attributes?" after ✕ with 0 points left) isn't
mapped to taps, since its buttons have no fixed x. Use the overlay's ✕ and
○ there. `ot_tapmenu_race_menu_up()` is also 1 while this panel is open.
Untested, so it is live only where every screen is open.

Still to do:
- tapping a point on the bar to set the value;
- checking on a device that a held ← / → counts as one point, not several.

## The in-race pause menu (built, untested)

The pause menu is overlay panel 6 (from the same notes):
- `V = [om+0x28]`, with vtable `0x19CD78`; `D = V-0x12EC`, with vtable `0x19CDC0`;
- open while `V+0x10` is set;
- a confirm prompt is up while `V+0x320` is set;
- cursor at `D+0xE9C`.

It has five items: continue, restart, options, quit and trick book. Their
text starts at x 233. The middle row is centred on y 237 and the pitch is H + 1.1,
where H is the font's line height, read at run time from `[[V+8]+0xC]`. Both were
measured on the emulator (2026-12-19): with H = 15, the text centres sit at
204.4, 220.0, 236.9, 252.4 and 268.9. The decomp's 0.92·H + 4 put taps one row out.

Taps follow these rules:
- **A row:** tapping a row moves the cursor there (↑/↓, the short way round).
  Tapping the current row runs it (✕). So Quit is three taps: Quit, Quit
  again, then "yes".
- **A confirm prompt:** only a tap on its "✕ yes" (x 190–315, y 222–262)
  sends ✕. Any other tap in the box (x 150–490, y 180–300) sends ○, and
  taps outside the box do nothing.
- **Never into a prompt by itself:** a move or press started on the list is
  dropped the moment a prompt comes up. Start and Y are never sent.

The options sub-page has no open flag yet, so taps there are not mapped. A
tap while it's up would only send ↑/↓, which can't commit anything. Use the
overlay buttons there.

`ot_tapmenu_race_menu_up()` is also 1 while the pause menu is open. Untested,
so it is live only where every screen is open.

To check on a device:
- whether H reads correctly (logged as "pitch");
- the row y's and the yes/no box;
- the slide-in time;
- which pad the presses arrive on.

## DVD Content's jukebox (built, untested)

Most jukebox items could not be tapped at first. On the emulator (2026-12-19) there were two separate faults:

- **Long moves gave up.** A move job had one 4-second deadline for the whole trip. On DVD Content's 8-item list, a tap on JUKEBOX from the top moved one row and stopped. The deadline now starts again after every step the game takes, so a move ends only when the cursor stops moving.
- **The jukebox is a list of lists.** The page's list at +0x28 holds the two track columns as its items: 11 tracks at x 40 and 10 at x 380, rows 22 apart from y 160 (found in memory dumps). Its current item is the column with focus, and ←/→ move between columns. The tap code used to treat this outer list as a carousel, so a tap on a track pressed → (a wrong press). Now a tap on a track picks the column under the finger by x and the track by y:
  - in the column with focus, it moves to the track, or presses ✕ on the current track to play it;
  - in the other column, it steps across first, then moves.

  This works only where every screen is open (OT_TAPMENU=all), until it has been seen working.
