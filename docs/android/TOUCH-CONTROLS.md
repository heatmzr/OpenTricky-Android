# Touch controls and controllers on Android phones

The Android phone build (`port/android/`, `OT_PHONE`) for a Galaxy S26 (2340x1080, about 19.5:9, 6.3"). This note covers the research, the chosen layout and why, DualSense support, and what has been tested.

Pictures of the default layouts, drawn from the real layout code (`port/android/tests/layout_svg.c`):

- [touch-layout-race.svg](touch-layout-race.svg): the race layout. The shaded areas are where the game's HUD sits.
- [touch-layout-menu.svg](touch-layout-menu.svg): the menu layout.

## 1. What the game needs

The phone uses the PS2 layout this port already uses everywhere (`port/src/ctlscheme.h`).

| Action | Button | How often, and with what |
|---|---|---|
| Steer, tuck (up), brake (down) | left stick / D-pad | always held: left thumb |
| Spins and flips in the air | left stick or D-pad | at the same time as grabs |
| Prewind, late spins, rail spins | **D-pad only** | |
| Jump | Cross: hold to crouch, release to jump | right thumb |
| Boost (ground) / tweak (air) | Square | right thumb, often with a grab held |
| Grabs | L1, R1, L2, R2: **any combination**, 15 grabs | right thumb, in the air |
| Uber | grab(s) + Square, with the meter full | |
| Look back | Triangle | rare |
| Cancel a jump | L3 while crouched | rare |
| Shove | right stick | rare |
| Pause / reset | Start / Select | rare |
| Menus | D-pad, Cross, Circle; shoulders on some screens | |

The hard part is that on a console the index fingers do the grabs while the right thumb does Jump and Boost. On a phone both thumbs are already busy, so the grabs and Square must be reachable by the right thumb, in combinations.

## 2. Research: how good mobile games do it

Sources were checked on 2026-12-18. Items marked *unverified* came from player reports only.

- **PPSSPP** ([controls docs](https://ppsspp.org/docs/settings/controls)) is the closest model: a console game with an overlay. It has a layout editor, opacity from 0 to 100, auto-hide when idle, and an auto-centring ("floating") stick. Its option *keep first touched button pressed when dragging* lets one finger hold several buttons by sliding. Its combo buttons give a haptic tap on press.
- **Call of Duty Mobile** ([Activision](https://blog.activision.com/call-of-duty/2019-10/Getting-a-Grip-on-the-Call-of-Duty-Mobile-Controls)) has a custom-layout mock HUD where you drag each element and set its scale and opacity. **Scale changes the touch area too.**
- **Minecraft Bedrock**: players can move and resize controls and choose between a joystick and a D-pad. Its own feedback threads ask for per-button size and opacity, complain about buttons that cannot be placed at the top of the screen, and ask for the old D-pad back ([feedback](https://feedback.minecraft.net/hc/en-us/community/posts/4681918652045)). Exact options *unverified*. The lesson: give both stick and D-pad, and keep the editor unrestricted.
- **Dolphin (Android)** gets complaints that the overlay hides the game, that there is no opacity setting, and that buttons can get lost off-screen with no reset ([bug 10678](https://bugs.dolphin-emu.org/issues/10678)). The lesson: an opacity setting, safe placement, and a **reset** button.
- **Descenders mobile** ([post-mortem](https://www.gamedeveloper.com/game-platforms/deep-dive-creating-the-touch-controls-for-descenders-on-mobile)) is an extreme-sports game with tricks. Its designers tried tilt, screen quadrants and eight trick buttons, and dropped all three. They kept a stick and a few large zones, and put tricks on gestures done in the air.
- **Shredsauce** (iOS snowboarding): App Store reviewers say grabs are nearly impossible on a small screen. The lesson: grabs need big, combinable targets, not small separate buttons.
- **Grand Mountain Adventure**: two "pole" zones, tap or hold to steer, swipe to jump and flip. **Alto's Odyssey**: one button, tap to jump and hold to flip. **True Skate**: two fingers act as the feet on the board. All three are built around their touch schemes. SSX Tricky's move set (15 grabs, boost, tweak, Ubers) is too big for one or two gestures, but their lesson holds: keep the common action big and under the resting thumb.
- **Snowboarding The Fourth Phase** shows trick buttons only in the air ([review](https://www.pocketgamer.com/snowboarding-the-fourth-phase/review)). Here the grab pad is drawn fainter on the ground, where grabs do nothing.
- **Android guidance.** Touch targets of at least 48 dp ([Google](https://support.google.com/accessibility/android/answer/7101858)). Haptics should be short and crisp, using predefined effects or primitives rather than long buzzes ([haptics principles](https://developer.android.com/develop/ui/views/haptics/haptics-principles)). Games may exclude up to 200 dp of each screen edge from the back gesture ([gesture navigation](https://developer.android.com/training/gestures/gesturenav)).
- **Stick feel.** A radial dead zone that is rescaled, rather than clipped per axis, keeps precision and has no jump at the edge ([Game Developer](https://www.gamedeveloper.com/disciplines/doing-thumbstick-dead-zones-right)). A floating stick that follows a thumb going too far is the common fix for "the stick feels bad".

## 3. The layout and why

### Race (countdown and race)

| Control | Where | Why |
|---|---|---|
| **Floating stick** | anywhere in the left 42% below the top band; it appears under the thumb | Players never miss it, and it suits every grip and hand size. It follows a thumb that goes past its ring. A fixed stick is one tap away in the editor. |
| Stick → **D-pad** | pushed past half way, the stick also presses the D-pad (8 directions) | Prewind, late spins and rail spins read only the D-pad. This keeps every move on one thumb without a second control (`OT_TOUCH_STICK_DPAD`). |
| **Jump (✕)** | the largest button, under the resting right thumb | It is the most-used button. Hold to crouch: a ring fills as you charge. Release to jump. |
| Cancel jump | drag the thumb well off Jump: a red ring and "LET GO TO CANCEL" appear; releasing there sends L3 | No extra button for a rare action. It works like a phone button you drag off to cancel. |
| **Boost (□)** | left of Jump, on the same thumb arc | Rolls over from Jump. Also the tweak and the Uber. |
| **Grab pad (L1 R1 / L2 R2)** | a 2x2 block above Jump and Boost, laid out like the shoulders (L on the left, 1 above 2) | Four big targets the thumb reaches by moving up from Jump. See the combinations below. Drawn fainter while you ride on the ground, where grabs do nothing. |
| Look back (△), Circle (○) | small: △ left of the cluster, ○ in the bottom-right corner | Rarely used, so they stay out of the thumb's main path. ○ sits *under* the Tricky gauge, not on it (measured, see The HUD). |
| Pause, Reset | small pills at the bottom centre | Nothing else lives there: not the HUD, not the thumbs. They are hard to hit by accident. |
| Shove | a quick swipe on the right half, away from the buttons | Rare. A gesture rather than another button (the Descenders lesson). |
| EDIT | a small pill at the top centre | The way into the layout editor. |

**Grab combinations with one thumb** (all 15):

- **Land on a seam** between two grab buttons: both. This covers the four side-by-side pairs.
- **Land in the middle** of the pad: all four.
- **Slide**: every grab button the thumb passes over stays held until it lifts. Slide L1→R2 for that diagonal pair, or L1→R1→R2 for a triple. This works like PPSSPP's slide option, but only adds within the grab pad and Boost.
- **Tweak and Uber**: hold the grab(s), then **flick down**: a short stroke downward from wherever the thumb is adds Boost (□), like swipe typing reads a stroke rather than an exact key. Sliding onto Boost or tapping it with a second finger still works. A sideways drift or a small wobble does not count.
- A second right-hand finger (claw grip) works anywhere: the overlay is fully multi-touch, with up to 10 fingers.

### Bumps and flips

- **Steering** starts just past the game's own dead zone (0.38), so the rider turns from the first few millimetres of thumb movement. Up and down are left as they were: the game's dead zone still ignores a light forward lean, and a flip takes a firm push (`OT_TOUCH_GAME_DEADZONE=0` goes back to the old curve).
- **The bump latch**: when the rider leaves the ground without a jump (a bump), up and down on the stick are ignored until the thumb comes back near the centre once, or for half a second at most. Without it, a thumb resting forward started a front flip at the bump that could not finish before landing: a crash. Steering, spins and grabs stay live, and a jump's air is never latched (`OT_TOUCH_AIR_LATCH=0` turns it off).

### Tilt steering (optional, off by default)

Turn the phone like a steering wheel to steer left and right. It is off at first. Switch it in the game's **Options → Extras → Tilt steering**, or with the editor's **TILT ON / OFF** button; both are the same switch, and the choice is saved. That way whoever is holding the phone can try it without touching a file. `OT_TOUCH_TILT=1` in env.txt turns it on from the start.

- **Centring**: it centres on however you hold the phone when a race starts, and when you switch it on. There is no fixed "flat" position to learn.
- **Feel**: 2.5° of play in the middle, and full lock at 25°. It is lightly smoothed against shaky hands. Lying flat, it does nothing.
- **Limits**: it only steers left and right, and only in a race. Tuck, brake, spins and flips stay on the stick. A thumb on the stick always wins over the tilt.
- **On screen**: a small level marked TILT above Pause and Reset shows where the steering is.
- **Battery**: the accelerometer is opened only while tilt is on.

Why optional and not the default:

- In the research, Descenders tried tilt and dropped it.
- SSX Blur's roll steering was liked, but it ran on a Wii Remote, not on the screen you are watching.
- On a phone, tilting also moves the picture in your hands.

So it is there to try: some people (and some parents) find it easier than a stick, others don't.

### Easy mode (optional, off by default)

For someone new to touch games. The editor's **EASY ON / OFF** button switches it, with the choice saved; `OT_TOUCH_EASY=1` in the env file turns it on from the start. In a race it changes three things:

- **Bigger controls**: the stick, Jump, Boost and the small buttons are 15% bigger. The grab pad keeps its size, because its buttons sit close together and any of them does the same thing here.
- **Tap for a trick**: any press on the grab pad is a grab, and each press is a different one (one grab, then pairs), so tapping the pad in the air shows a range of tricks without learning the combinations. Flick down still adds Boost for the tweak and the Uber.
- **Lighter flips**: in a jump's air, up and down get the same lift as steering, so a flip starts at about 40% of the ring instead of 56%. On the ground and in a bump's air (the latch) nothing changes, so a resting thumb still does not flip.

Boost stays manual on purpose: holding it all the time would spend the meter that the Uber needs.

### Menus (everything else)

A D-pad on the left (8-way, with a centre dead zone) and the four face buttons as a diamond on the right, where a PlayStation player expects them. L1/L2 and R1/R2 sit in the upper corners, for the screens that page with the shoulders. Start (right) and Select (left) sit in the side margins, between the shoulders and the D-pad / diamond, and EDIT at the top of the left margin. The menus are drawn in a centred 4:3 frame, so on a phone the margins are empty, and nothing covers the game's titles and bottom-line text. In the emulator, START/SELECT at the bottom centre covered "Continue to venue selection", and EDIT covered "Rider Profile".

The overlay picks the layout itself: race state 3 or 4 means race, anything else means menus (`ot_phone.c` reads it as `hud_anchor.c` does). The race pause menu works from the race layout: the stick moves through it (the D-pad output) and ✕ / ○ / PAUSE answer it.

**Tapping menu items directly** works on the screens tested so far: the title, the mode and character carousels, the course select and several setup lists ([TAP-MENUS.md](TAP-MENUS.md)). On the others, use the on-screen D-pad and buttons. It is done screen by screen because the game draws its menus as pictures in a 640x480 view and keeps no list of items or their positions that the port could test a tap against. Each kind of screen (lists, the mountain/course carousel, the name keyboard) needs its own reverse engineering of where the game keeps the current choice.

### Videos

During the title's videos (the intro, and any other movie), the overlay draws nothing, so the video is seen whole. A tap anywhere skips it, by sending Start. The renderer reports each movie frame (`d3d8_VideoFrameNow()`), and the controls come back half a second after the last one.

The aim for later is to show the buttons only where they are needed (loading, the race). That needs every menu to answer taps (section 3, Menus). Until then, the menu layout stays on screen in the menus.

### Button names (PlayStation, Xbox, GameCube)

The editor's **NAMES** button cycles through three sets of names for the same buttons, and the choice is saved. `OT_TOUCH_BUTTONS=ps|xbox|gc` in env.txt sets it from the start.

| | ✕ | □ | ○ | △ | L1 | R1 | L2 | R2 | Select |
|---|---|---|---|---|---|---|---|---|---|
| PlayStation (default) | ✕ JUMP | □ BOOST | ○ | △ LOOK | L1 | R1 | L2 | R2 | SELECT |
| Xbox | A | X | B | Y | LB | RB | LT | RT | BACK |
| GameCube | A (big, green) | B (red) | X | Y | L | R | ZL | Z | BACK |

The GameCube's A = jump and B = boost ("Turbo") come from a pre-release preview of the GameCube version, not its manual. The GameCube had only L, R and Z, so the fourth grab gets a made-up "ZL". This option renames only the touch buttons. The game's own on-screen prompts follow `ButtonStyle` (PS2 by default). A GameCube set for those would need pictures drawn for the button-picture system.

### Back gesture or key

In a race it pauses. In menus and in the pause menu it backs out (○), so it answers "no" to "Are you sure?"; to race on, choose Continue. In the editor it saves and closes.

### Look

The buttons are dark discs with a white rim and the four PlayStation symbols in their colours. Opacity starts at 50% (changed with FADE − / + in the editor, or `OT_TOUCH_OPACITY`). A held button lights up. Short captions under Jump, Boost and Look back help a first race. Everything is drawn by the port over the finished picture. It is not part of the game's image, so screenshots and the HUD are untouched.

### Haptics

Short, crisp taps, as Android's guidance asks:

- **tick** on every press, and when a slide adds a grab;
- **click** on a jump release;
- **heavy click** when a jump cancel arms and when it fires.

`OT_TOUCH_HAPTICS=0` turns them off. While you play by touch, the game's own rumble (landings, crashes) runs on the phone's motor at 60% (`OT_TOUCH_RUMBLE`, 0 to 1). The taps use Android's touch haptics channel, so the phone's *Touch feedback* setting also governs them.

### The HUD

The race HUD is scaled to the screen's height and pinned to the edges by `hud_anchor.c`:

- left column: place, progress bar, speed, time;
- right column: score and the Tricky gauge;
- middle: countdown, CHECKPOINT, UBER TRICK, combos.

The controls avoid it:

- nothing in the top quarter except the small EDIT pill;
- the stick and clusters are inset from the screen sides by at least 0.1 of the height;
- the bottom centre holds only the two small pills.

The phone's `settings.ini` also sets **RaceHud=80** (from the default 85), so the HUD's columns are narrower.

**Checked in the Android Emulator (2026-12-18)**, at 2340x1080, RaceHud=80, in a Garibaldi race:

- Left column (place 2nd/6, the progress bar at x≈140, speed and time at the bottom left): clear of the stick. The floating stick appears where the thumb lands, so a thumb placed very low can sit near the speed.
- Right column (score at the top right, the **Tricky gauge**: its logo at about y 300–390 and the vertical bar at x≈2178 from y≈420 to 845): with the first layout, **○ sat on the gauge and ✕ covered its lower end**. Fixed by moving ✕ left (its right edge is now at x≈2129), ○ to the bottom-right corner below the gauge, and □ left to make room. R1's corner comes within a few pixels of the "tricky" logo; nothing covers it.
- Middle (GO!, countdown): clear.

The new layout was checked by drawing it over a screenshot of the real HUD. The overlay was then rebuilt; the new layout itself has not been seen on the emulator.

## 4. Button pictures in the game (menus, lessons, trick names)

**Found in the emulator, and fixed:** off Windows, the port first loaded none of its own button pictures, because `load_res()` in `nv2a_btnicons.c` was a stub there. It was fixed with stb_image reading `res/<name>`. In the emulator the title's prompt then showed the PS2 ✕.

The game's own button prompts (BTNICONS, which texture packs can replace) stay. They are made true for the phone:

- `settings.ini` sets **ButtonStyle=ps2**;
- the touch buttons carry the same symbols and names (✕ ○ □ △, L1 R1 L2 R2).

So a trick listed as L1 + R2 is pressed with the buttons labelled L1 and R2, and a DualSense matches too.

Possible later work, not done: a "touch" picture set that shows *where* a button is on screen, and lesson text written for touch ("hold Jump"). The VR build needs the same kind of change for its Touch controllers (`docs/quest/CONTROLS.md`, section 5).

## 5. DualSense (and other controllers)

| | USB (USB-C cable) | Bluetooth |
|---|---|---|
| Who reads it | SDL's HIDAPI PlayStation 5 driver (turned on for the phone build only) | Android's own driver (`hid-playstation`), read by SDL as an Android game controller |
| First use | Android asks once to let the game use the USB device | pair it in Android's Bluetooth settings (hold Create + PS button until it flashes) |
| Buttons, sticks, triggers | yes | yes |
| Rumble | yes (SDL) | yes, through Android's InputDevice vibrators: SDL 2 cannot do it there, so the port does it in `PhoneActivity.padRumble` |
| Light bar | snow blue (set when it connects) | no (SDL cannot reach it through Android's driver) |
| Player light | player 1 | the system's |
| Adaptive triggers | not used. SDL 2 has no trigger API, only raw effect reports. The Xbox game has no trigger effects to map, so this is left off. | no |

The mapping goes by position, as the game expects. SDL reports every controller as an Xbox-style pad, and `ot_pad.c` turns that into XInput:

| DualSense | XInput | The game (PS2 layout) |
|---|---|---|
| ✕ | A | Jump |
| ○ | B | Circle |
| □ | X | Boost / tweak |
| △ | Y | Look back |
| L1 / R1 | LB / RB | grab L1 / R1 |
| L2 / R2 | LT / RT (analog) | grab L2 / R2 |
| Create | Back | Select (reset) |
| Options | Start | Start |
| L3 | left stick press | cancel jump |
| PS button, touchpad | not used | |

## 6. Screen

- **Landscape, both ways round** (`sensorLandscape`).
- **Full screen**, immersive sticky (SDL), drawn under the camera hole (SDL's short-edges cutout mode). The overlay keeps out of the hole and the gesture bar by reading Android's safe insets.
- **Shape**: `ScreenShape=auto` and `Resolution=auto` give the phone's own 2340x1080 and shape (19.5:9) through `aspect.c`. The 3D is wide; menus keep their 4:3 frame (`Menus=4:3`).
- **Rate**: the game makes 60 pictures a second. By default the display is asked for 60 Hz (`OT_PHONE_REFRESH=60`), so every picture shows once with no judder, and the panel uses less power. 120 is available.
- The screen stays on while the game runs.
- Swipes in from the sides over the bottom 200 dp steer instead of going "back".

## 7. Files

| File | What |
|---|---|
| `port/android/build_android.sh` | builds `dist/android/Tricky-Unbound-Phone.apk` (package `com.opentricky.phone`, beside the Quest app) |
| `port/android/AndroidManifest.xml`, `java/.../PhoneActivity.java` | the app: haptics, rumble, safe area, display rate, edge swipes |
| `port/android/assets/` | the first-run `settings.ini` and `SSX Tricky env.txt` |
| `port/src/android/ot_phone.c` | the glue: link-time wraps of `SDL_GL_SwapWindow`, `XInputGetState/SetState`, `SDL_GameControllerRumble`; events; game state; controllers |
| `port/src/android/ot_touch.c` | layouts, fingers → pad, the editor |
| `port/src/android/ot_touch_draw.c` | the overlay, OpenGL ES 3 |
| `port/android/tests/` | PC tests of the touch logic, and the layout pictures |
| `port/posix.cmake` | `OT_PHONE` option (default off: the Quest build is unchanged) |

No shared game code changed: the phone hooks in at link time (`-Wl,--wrap`). `ot_android.c`, which handles the files folder, log and env.txt, is reused as it is.

## 8. Tested and not tested

See [Status in BUILDING.md](BUILDING.md#status).
