# Controls on Quest: research, what we have, the adaptive design, the tutorial

## 1. What the game itself reads (authoritative)

The disc's `data/config/btnmap0.dat` (config 1) and `btnmap1.dat` (config 2) are the game's control maps: plain text, rewritten at load by `port/src/ctlscheme.c`. Xbox names: A, B, X, Y, BLACK, WHITE, LSHIFT/RSHIFT = the triggers, BACK, START, ANALOG_PAD = the D-pad, ANALOG_JOY_L/R = the sticks.

| Action | Config 1 (default) | Config 2 |
|---|---|---|
| Jump (hold to crouch, release) | A | A |
| Boost (ground) / tweak (air) | B or X | B or X |
| Reset | BACK | BACK |
| Look back | (none) | BLACK |
| Late-spin mode | BLACK held | (none) |
| Grabs (15 slots) | LT, Y, RT, LT+RT, Y+RT, Y+LT, Y+LT+RT (the Xbox fills 7) | same |
| Turn | D-pad X or left stick X | same |
| Brake / crouch (tuck) | D-pad or left stick, down / up | same |
| Spin / flip in the air | D-pad or left stick | same |
| Air turn / air tilt | left stick | same |
| **Prewind spin / flip** | **D-pad only** (the stick turns while crouched) | D-pad or left stick |
| Late spin / late flip | D-pad only | D-pad only |
| Rail spin | D-pad only | D-pad only |
| Shove | right stick | right stick |

The PS2 layout (this port's default) rewrites config 1: grabs on the four shoulders (all 15 combinations), boost/tweak on Square, AnticAbort on L3, look back on Triangle, and **spins and flips on the D-pad alone**.

## 2. Across the series (web research, 2026-12-17)

Sources and confidence are in the research notes. Confirmed or seen in excerpts:

- **Constant:** hold to crouch and release to jump (charge = height). A direction held while crouched prewinds, and longer is faster. Shoulder buttons grab. One button is boost on the ground and tweak in the air. Tricks fill the meter; a full meter allows Ubers (grab + boost button). Spelling TRICKY gives unlimited boost. Shove is on the right stick. Reset is a button.
- **SSX 3:** handplants, a dedicated Uber button, tiered Ubers.
- **On Tour:** Monster tricks on right-stick directions.
- **SSX (2012):** grabs as a two-step right-stick gesture, or face buttons ("classic"), switchable. Tweak on the trigger. Rewind.
- **Handhelds** cut the grab buttons (GameCube 3, PSP 2, N-Gage keypad).
- **SSX Blur (Wii), the motion prior art:** Nunchuk roll steers (blend with the stick adjustable). Flick up to jump. Flick the Remote sideways or up/down to spin or flip. Z + tilt picks one of 4 grabs. A to land clean. Ubers are drawn shapes. Steering by roll and grab-by-tilt read as natural. **Drawn shapes were unreliable** and a common complaint.

## 3. What we have tried on Quest

| Version | Result on device |
|---|---|
| Stage 1 map (DESIGN-STATUS): left stick = stick, right stick replaces it during a jump window, grips/triggers = L1/R1/L2/R2, B = Square | **Flips impossible** (2026-12-17): the PS2 layout put Spin/Flip on the D-pad alone. Prewind, late spins and rail spins impossible too (D-pad only, even on the Xbox). |
| Fix (this build): `XBOX_CTL_STICK_TRICKS` (on by default on Android) | Spin/flip from the stick or D-pad. Prewind from the stick, as config 2. Not yet tested on device. |
| `OT_PAD_TRACE=1` | Logs what the controllers send (`[PAD]`) and what the game reads after the bindings (`[PAD-GAME]`). Use it on any "button does nothing" report. |

In the air a firm stick push also presses the D-pad (`OT_VR_STICK_DPAD=0` turns it off), so a spin or flip started in the air keeps
going. Crouched, a mostly sideways push winds only a spin and a mostly up or down one only a flip (`OT_VR_WIND_GUARD=0`: as before).
Neither is tested on a headset in this version.

Still missing: rail spins (D-pad only). Shove versus right-stick tricks share the right stick.

## 4. Adaptive design

The game starts on a flat screen ([INSTALL.md](INSTALL.md) says how to get back to it). There are three more view modes with the same controls. **They are not checked in this version, so please leave them off:**

- **3D screen:** the same screen, with depth.
- **Chase view (3D):** the game's camera behind the rider, in stereo. Your head looks around; the camera does not turn with your head.
- **First person (POV):** from the rider's head, with comfort options (horizon lock, vignette, snap recentre).

The game's state decides what each control does. The state comes from the rider block, which still has to be reverse-engineered (AUDIT #5): grounded, crouching, airborne, on rail, crashed, Uber-ready.

| State | Left stick | Right stick | A | B | Grips / triggers |
|---|---|---|---|---|---|
| Riding | steer, tuck (up), brake (down) | shove (left/right/forward) | hold: crouch | boost | (grab buttons do nothing on the ground) |
| Crouching (A held) | **prewind**: direction = spin/flip, hold longer = faster | prewind too (thumb stays on it) | release: jump | — | — |
| Airborne | spin / flip / off-axis | **virtual D-pad**: late spin/flip | — | tweak | grabs (4 single, 15 combinations) |
| Rail | balance | **virtual D-pad**: rail spin | jump off | — | grabs |
| Uber ready (meter full) | — | — | — | Uber = grab(s) + B, as the game | haptic pulse when ready |
| Crashed | — | — | mash to recover (if the game has it) | — | — |

The virtual D-pad (right stick → `ANALOG_PAD` only while airborne or on a rail) removes the remaining D-pad-only gap without taking shove away on the ground. Until the rider state is located, "airborne" is approximated by the jump window (A held or released less than `OT_VR_AIR_WINDOW_MS` ago).

**Optional motion layer (later, off by default):** from Blur, what worked. Controller roll steers, blended with the stick (adjustable). A grip held plus the hand's position picks the grab: hand forward = nose, back = tail, down = indy/melon. **No drawn shapes** for Ubers: keep the game's grab + B.

**Easy mode:** chase view, motion off, "assist" thresholds (longer air window, bigger deadzone, auto-recentre), and the tutorial below.

## 5. Learning the game's UI, for a tutorial

What the port already has:

- The game's own **lessons** (game mode 6, `GAME_MODE_VA 0x1DEC94`) teach each move with on-screen button pictures and text.
- **BTNICONS** (`nv2a_btnicons.c`) replaces the button pictures in menus, HUD and lessons (Duke, modern Xbox, PS2 sets: the `res/BTN_*`, `XBM_*`, `PS2_*` files).
- **ctlscheme** rewrites the lesson and trick text (`lessons PS2`, `trick text PS2`).

Plan:

1. Add a **Touch button set** to BTNICONS (A, B, X, Y, grips, triggers, sticks, with a left/right hand mark) and a Touch lesson pad picture (`XBM_LESSON_PAD` equivalent).
   **Button set built 2026-12-18, not seen in the headset:** `XBOX_BUTTON_ICONS=quest`, the Quest default in `SSX Tricky env.txt`. Each picture shows the Touch control that sends that button (`ot_vr_input.h`):
   - A → A; X (Square, boost / tweak) → **B**; Y → Y; Back → Y with a hold ring;
   - White / Black (L1 / R1) → LG / RG; LT / RT → the triggers; Start → ≡;
   - the D-pad → the right stick with arrows (the virtual D-pad in the air); the sticks → L / R;
   - B (Circle) has no Touch control in this layout, so it shows a dim, empty button.

   It is the modern style with its own pictures (`nv2a_btnicons.c`, pad 2, resources `BTN_Q_*`). The pictures are drawn by `port/assets/btnicons/drawn/draw_quest.py`. Still the Xbox drawings: the lesson pad picture (`XBM_LESSON_PAD`) and the Configure Controller pad (`XBM_CONFIG`). They are whole-controller pictures with markers at fixed places; a Touch pair is the next step. The phone build keeps `ps2` (its touch buttons carry the PS2 symbols), so this changes nothing there.
2. Rewrite the lesson text through ctlscheme's text pass for the Touch map, so "press Square" reads "press B (right hand)".
3. Lessons that teach D-pad moves (late spins, rail spins) get the virtual D-pad wording.
4. A short VR-only intro before the first lesson, in the 2D layer: which hand does what, how to recentre, how to switch chase view and POV. This needs the game's text and font path (`data/lang/*.loc`, `data/fonts/*.ffn`, already HD-indexed) or an overlay drawn by the XR layer.

Order: test the stick-tricks fix → locate rider state → virtual D-pad → Touch icons and lesson text → VR intro.

## 6. Leads found (2026-12-17, from the disc, not yet used)

- **Rider state from its animation.** `default.xbe` names the rider's animations by state: `A_` in the air (`A_FALLRECOVER`, `A_LANDBOBBLE`, `A_FAKIETOAIR`), `J_` take-off (`J_TAKEOFF`, `J_TAKEOFFFLIPFWD`, `J_TAKEOFFSPINBS`), `RSA_` / `RSJ_` rails (`RSA_INTOFSAIR`, `RSJ_FSTAKEOFF`), `B_` bails (`B_CRUISE2CRASH`), `T_` / `TW_` grabs and tweaks, and each rider's Uber. The `bx` / `ex` / `fr` prefixes are probably the start, end and frames of each. Finding the rider's current-animation field (the rider block, `race+0xC4` entries) gives grounded / air / rail / crash without decoding the physics. That is what the adaptive controls (section 4) need. The names sit in one table of 1858 string pointers at `0x1AB218` (prefixes: `sc` scripts 507, `RS` rails 181, `A_` air 80, `R_` riding 67, `T_`/`TW` grabs and tweaks 130, `J_` jumps 57, `RR`, `RT`, `MA`, `UT`...). At start `sub_0005FFB0` hashes the first 1412 (`sub_0012CEA0`) into `0x1C9900`: an animation's id is its index there. Next step: a probe that logs which rider words hold one of those indices or hashes, while a scripted run jumps and lands (`XBOX_INPUT_AUTOPRESS`). The PC build can run it as well as the headset.
- **The game's lessons.** `data/tutorial/trickdef.dat` (10 KB, binary) and one `.big` per rider (`brod.big`, `eddi.big`, ... 45-56 KB) hold the Trick Tutorial's lessons. Decoding them gives the lesson steps the Touch tutorial can reuse.

- **Riding on the ground, already known.** `fps_cap.c`'s leg smoothing reads the rider's `+0x454 == 2` and `+0x458 == 3` as "riding on the ground" (any other value: jump, landing, fall, trick). A first state signal for the adaptive controls: the virtual D-pad on the right stick only when that is not true.
