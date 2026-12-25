# Tricky Unbound on an Android tablet (Galaxy Tab S6, SM-T860)

The phone build (`docs/android/BUILDING.md`, `TOUCH-CONTROLS.md`) also runs on tablets. This note says what changes on a tablet, why, and what has been tested. It was written for a Samsung Galaxy Tab S6 Wi-Fi (SM-T860).

## 1. The device

Checked on 2026-12-18 ([Notebookcheck review](https://www.notebookcheck.net/Samsung-Galaxy-Tab-S6-Tablet-Review-Top-technology-at-a-premium-price.439947.0.html), [Notebookcheck specs](https://www.notebookcheck.net/Samsung-Galaxy-Tab-S6-SM-T860.436648.0.html), [Wikipedia](https://en.wikipedia.org/wiki/Samsung_Galaxy_Tab_S6), [Samsung's SM-T860 update notes](https://doc.samsungmobile.com/SM-T860/009690191022/eng.html), [SamMobile on Android 12](https://www.sammobile.com/news/galaxy-tab-s6-tab-s6-lite-are-getting-android-12-one-ui-4/)):

| | Galaxy Tab S6 (SM-T860, Wi-Fi) | What it means here |
|---|---|---|
| Screen | 10.5" Super AMOLED, 2560x1600 (16:10), 288 ppi, **60 Hz** | One unit of the touch layout (the screen's height) is about 141 mm. On the Galaxy S26 it is about 67 mm. |
| Body | 244.5 x 159.5 x 5.7 mm, 420 g; bezels about 8 mm on every side | Held in two hands at the sides. The front camera is in the bezel, so the screen has **no cutout**. |
| Chip | Snapdragon 855, **Adreno 640** (OpenGL ES 3.2) | ES 3.2 as the build asks (`glEsVersion 0x00030002`), so no emulator workaround is needed. The GPU is from 2019, much slower than a 2026 phone's. |
| RAM | 6 GB (Notebookcheck's SM-T860); an 8 GB / 256 GB version exists | About 2-3 GB is left for a game in front. |
| Android | launched on 9; the last major update is 12 (One UI 4.1), security updates into 2023 | It meets the build's `minSdk 29` (Android 10). `targetSdk 32` is Android 12L, so nothing new is asked of the app. |
| Smallest width | 1600 px at density 2.0 = **800 dp** | Well past Android's 600 dp tablet line. |

The brief's facts were all right. The RAM depends on the version: 6 GB on the SM-T860 that was reviewed.

## 2. One APK, not a second package

The same phone APK (`Tricky-Unbound-<version>-phone.apk`, or `Tricky-Unbound-Phone.apk` when you build it; package `com.opentricky.phone`) works out at start which kind of device it is on:

- `PhoneActivity.onCreate` calls `DeviceSetup.apply` before SDL loads the game's library. `DeviceSetup` reads Android's `smallestScreenWidthDp`. It is the same whichever way the device is turned. At 600 dp or more it sets `OT_FORM=tablet`, otherwise `OT_FORM=phone` (`Os.setenv`, the process's own environment, which the game reads).
- On a tablet's **first run** it writes the tablet's `SSX Tricky env.txt` and `settings.ini` (`port/android/assets/tablet/`) into the files folder. The game then sees them there and does not copy the phone's. A file that is already there is kept.
- The touch layouts take their defaults from `port/src/android/ot_tablet.c` when `OT_FORM=tablet`, and from the phone's table otherwise.

Why one APK:

- **The game files.** Each package has its own `Android/data/<package>/files`. A second package would need a second copy of the disc files, and of an HD pack (another 734 MB).
- **One build, one install.** The tablet's differences are a table of positions and two text files. Nothing in the native code differs, so a second package would only add a second build to keep in step.
- **The standard line.** 600 dp is Android's own phone/tablet boundary (`sw600dp`). It also gives an unfolded foldable the tablet layout, which suits its square-ish screen.
- **It can be overridden.** `OT_FORM=phone` or `OT_FORM=tablet` in `SSX Tricky env.txt` wins over the detection, since env.txt is read after `DeviceSetup` and before the touch controls start.

Limits:

- The form is read at start. A foldable folded or unfolded during a game keeps its layout until the next start.
- If the phone APK was used on the tablet before this change, its phone `settings.ini` and env.txt stay. Delete both from `Android/data/com.opentricky.phone/files/` to get the tablet's. The touch layout follows the device either way.

## 3. Touch layout

The layouts are in units of the screen's height (`ot_touch.h`). The phone's table on the tablet would make every control **2.1x larger in the hand**, and put the clusters twice as far from the sides. The stick would sit 48 mm in, and the grab pad 81 mm in, beyond a thumb that holds a 420 g tablet. So the tablet has its own table (`ot_tablet.c`).

Rules for it:

- **Reach.** Every race control the thumbs use stays within **65 mm** of the side edge held, centre plus radius. That is the comfortable sweep of a thumb whose hand also carries the tablet. Hands hold a tablet at the sides, a little below the middle, and the bottom edge rests on the fingers. So the clusters are also a little higher than on the phone.
- **Size.** Controls are about 1.1-1.5x their phone size in millimetres (Jump 21 mm across), never under 48 dp. The stick is the exception: its radius is the thumb's travel to full lock, so it stays near the phone's 10 mm (11.4 mm). Its catch area is the left 42% of the screen, whatever its size. With the new steering curve (past the game's 0.3805 dead zone), steering starts 2.9 mm out. A bigger screen gives room, and the thumb is further from the glass at the sides.
- **Shapes kept.** The grab pad keeps the phone's ratio of gap to button size (7.5 mm buttons, 17 mm apart). A thumb on a seam still presses both, and on the middle all four.
- **The HUD.** The race HUD is scaled to the height, so it sits at the same place relative to the height on 16:10 as on the phone. Its right column holds the Tricky gauge: on the phone it is the strip x > W − 0.19·H, from the top quarter down to about 0.78·H (TOUCH-CONTROLS.md, The HUD). On the tablet, Jump, Boost and ○ sit below that strip, so Jump is lower than a thumb would choose by itself (19 mm up). The grab pad's right edge is 0.197·H (28 mm) in, left of the strip. The test checks this rule, but it comes from the phone's measurements and has **not** been seen against a real race at 16:10.

Race (mm on the Tab S6: from the side edge, up from the bottom, radius):

| Control | Phone (S26) | Tablet |
|---|---|---|
| Floating stick (rest) | 23, 21, r 10 | 37, 42, r 11.4 |
| Jump ✕ | 20, 11, r 7 | 31, 19, r 10.6 |
| Boost □ | 35, 8, r 5.4 | 54, 14, r 8.5 |
| Look back △ | 44, 18, r 3.7 | 58, 35, r 6 |
| ○ | 5, 5, r 3.7 | 10, 11, r 6 |
| Grab pad R1 R2 / L1 L2 | 20 / 31 in, 27-38 up, r 4.8 | 35 / 52 in, 51-68 up, r 7.5 |
| Pause, Reset | bottom centre, ±7 mm | bottom centre, ±14 mm, r 5 |
| EDIT | top centre | top centre |

Pause and Reset stay at the bottom centre. On the tablet a hand has to leave its grip to reach them, and that is the point: they are never pressed by accident, and Back pauses too. Everything that is measured from the edges, such as the floating stick's zone (the left 42%), the shove swipe and the editor, works as on the phone. Those thresholds follow the controls' own size, or the HUD, which also scales with the height.

Menus: a 16:10 screen leaves only 19 mm on each side of the menus' 4:3 frame (the phone has 60 mm). So the D-pad and the ✕○□△ diamond are smaller (D-pad 26 mm across, buttons 12 mm) and sit low in the corners. The shoulders, Start, Select and EDIT go in the narrow side margins. Back sits just inside the frame, at the top left. It shows only with `OT_TOUCH_MENU_BUTTONS=auto` (the default for new installs), on menu screens where taps do everything else. The low corners do overlap the frame's lower corners, at 50% opacity. In the emulator on the phone, the bottom-centre text ("Continue to venue selection") was the one thing a control covered. Here the bottom centre stays free.

Pictures, drawn from the table by `port/android/tests/test_tablet.c`:

- [touch-layout-tablet-race.svg](touch-layout-tablet-race.svg)
- [touch-layout-tablet-menu.svg](touch-layout-tablet-menu.svg)

The editor (EDIT) works as on the phone: moves and sizes are saved in `touch_layout.txt`, and RESET goes back to the tablet's defaults.

## 4. Settings that differ (first run on a tablet)

| Setting | Phone | Tablet | Why |
|---|---|---|---|
| `Resolution` (settings.ini) | auto (2340x1080) | **1920x1200** | 3/4 of 2560x1600 in the same 16:10 shape: 2.3 megapixels instead of 4.1, about the phone's 2.5. The Adreno 640 is far slower than a 2026 phone's GPU, and a 5.7 mm tablet slows down when warm. `auto` gives the full 2560x1600. |
| `RaceHud` | 80 | **70** | The HUD scales with the height, so on 141 mm it is twice its phone size in the hand. 70, the smallest, keeps it in the top corners and the upper sides, away from the thumbs. |
| `OT_PHONE_REFRESH` (env.txt) | 60 (120 possible) | 60 | The Tab S6's panel is 60 Hz only, the game's own rate. PhoneActivity picks the nearest mode, so 120 would also end at 60. |
| HD pack | off by default; 1024 MB when on (12 GB phone) | off by default; 768 MB when on (6 GB) | `OT_HD_AUTO=1` in env.txt turns on a pack in `files/hd`. Off until tried on the real devices. The memory is set from the RAM: see TEXTURE-PACKS.md. |
| `TextureFiltering` (anisotropic) | 16 | **8** | Sharp distant slopes, which an HD pack needs. Cheap on the Adreno 640. 16 is to be measured on the Tab S6. |
| `OT_FORM` | phone | tablet | Detected. The line is in the tablet's env.txt, commented out. |

Everything else is the phone's: FrameRateLimit 60, VSync on, ButtonStyle ps2, SMAA and soft shadows off (not in the GLES renderer), haptics and rumble on. The tablet's motor is weaker than a phone's, but it is there. Tilt steering stays off by default, and it is harder work with 420 g in your hands.

## 5. Files

| File | What |
|---|---|
| `port/android/java/com/opentricky/phone/DeviceSetup.java` | form factor, the tablet's first-run files, HD pack defaults |
| `port/android/assets/tablet/` | the tablet's `settings.ini` and `SSX Tricky env.txt` |
| `port/src/android/ot_tablet.c`, `ot_tablet.h` | the tablet's default touch layouts |
| `port/android/tests/test_tablet.c` | PC checks: reach, overlap, size, HUD band; draws the SVGs |
| `port/android/hd_pack.sh` | copies your own HD pack's used files to the device (TEXTURE-PACKS.md) |
| `port/posix.cmake` | `ot_tablet.c` added to the `OT_PHONE` sources |

Small hooks in the phone build's own files:

- `ot_touch.c`: includes `ot_tablet.h`, and `layout_reset` takes `ot_tablet_layout()` when it is not NULL;
- `build_android.sh`: packs `assets/tablet/`, and copies the tablet's env.txt to `dist/android/SSX Tricky env (tablet).txt`;
- `PhoneActivity.onCreate`: calls `DeviceSetup.apply(this)` before `super.onCreate`, where SDL loads the library;
- the phone's env.txt: its HD section describes the automatic pack.

**Game files on a tablet.** The disc image takes 3 GB. The trimmed `game` folder from BUILDING.md ("Less space") takes 1.6 GB and works the same on a tablet. Make it with `trim_game.py ... --no-pack`: without that, the tool packs the sound archives for the TV build, which phones and tablets cannot read. Push it as `files/game`; when both are there, the folder wins, and the `.iso` can then be deleted from the tablet. If `adb push` stops with `remote secure_mkdirs failed`, the device won't let adb make folders inside the app's folder. Make them first with `adb shell mkdir -p`, one per folder in `game`, and then push again.

## 6. Tested and not tested

Tested:

- `test_tablet` (gcc, WSL), at 2560x1600, density 2.0. Every control is on screen, no two overlap, none is under 48 dp, the thumbs' race controls are within 65 mm of their side, nothing is in the top quarter, and the right cluster is clear of the gauge's band. Without `OT_FORM` the phone's layouts are used (NULL). It passes.
- The phone's own `test_touch`, built with `ot_tablet.c` linked in: "ok: 0 failure(s)". The phone's layouts are unchanged.
- `hd_pack.sh` on an extracted Bl4ckH4nd pack (`NO_PUSH=1`): 1,807 files, 734 MB staged. 12 names in the index are not in the pack.
- The APK built cleanly on 2026-12-18 with the hooks in. `ot_tablet.c` is compiled into the game's library (`libmain.so`), `DeviceSetup` is in the dex, and the APK carries `assets/tablet/settings.ini` and `assets/tablet/SSX Tricky env.txt`.

Not tested:

- **An x86_64 Android emulator** (set to 1600x2560, density 320) confirmed the Java side only: `device: smallest width 800 dp: tablet` and the first-run files. It runs the game's arm64 library through ARM translation, which keeps its own environment, so what `DeviceSetup.java` sets (`OT_FORM`, `XBOX_HD_*`) does not reach the game there. Its screenshots show the **phone's** layout at tablet size. On the emulator, put those lines in `SSX Tricky env.txt` itself. A real arm64 device has no such gap: the Tab S6 logged `[tablet] form factor tablet` (section 8).
- **The real Tab S6** ran on Dec 19 (section 8). Still not tried there: 2560x1600, an HD pack, a long heat run, and the Dec 19 changes (the ✕ fix and the 11.4 mm stick).
- The HUD's position against the tablet layout comes from the phone's measurements, not seen at 16:10.
- The HD pack in the game on Android: memory, load time, and the RAM detection.

## 7. Checking on the real Tab S6

With the tablet plugged in by USB and USB debugging on, take its serial from `adb devices`, then:

```bash
port/android/tablet_check.sh <serial>            # install, start for 90 s, collect
port/android/tablet_check.sh <serial> collect    # collect again, after a race
```

The script names the tablet with `-s` in every adb call. On the tablet it only installs or updates the APK, starts the game, and reads the log, settings, screenshot, memory and thermal state. It never reboots, uninstalls, changes settings or clears data. The game files must already be on the tablet: see [INSTALL.md](INSTALL.md), which also has the smaller game folder (1.5 GB instead of 3; tried on a tablet emulator, not on the real tablet). The results go to `build/tablet-check/<serial>/`.

What to look for:

- in the log, `device: smallest width 800 dp: tablet` and `[tablet] form factor tablet`, and the tablet's `settings.ini` (Resolution=1920x1200, RaceHud=70, TextureFiltering=8);
- in a race: the frame rate (`XBOX_SHOW_FPS=1` in env.txt); thumb reach for Jump, Boost and the grab pad; whether the grab pad or Jump covers the Tricky gauge; and heat after 15 minutes;
- then `Resolution=auto` (2560x1600) and `TextureFiltering=16`, to see whether they hold 60;
- with an HD pack (TEXTURE-PACKS.md, `OT_HD_AUTO=1`): `[HDTEX] on ... budget 768 MB`, memory in `meminfo_app.txt`, and how long textures take to sharpen.

## 8. Results on the real Tab S6 (2026-12-19)

The SM-T860 used runs Android 12 at density 360 (711 dp wide, not the 800 dp of the default density). It has 5.3 GB of RAM reported. The APK and a disc image made from our own copy of the game were installed. Results:

- **Detection:** the log said `smallest width 711 dp: tablet` and `[tablet] form factor tablet`, and the tablet's settings.ini and env.txt were written on the first run.
- **Picture:** 1920x1200 with anisotropic filtering (8x).
- **Frame rate:** 60 in a race (1,200 frames in 20 s), and about 50 through the menus and loading. The panel's only mode is 60 Hz.
- **Memory and heat:** 464 MB (PSS). The chip went from 45 to 49.7 °C during a few minutes of play, with no thermal throttling.
- **Touch layout:** the menus and a race were played by touch. In the race screenshot, the grab pad's right edge clears the Tricky gauge's bar by about 100 px, and Jump clears it by about 20 px. ○ is under the gauge, the stick ring is clear of the progress bar, and Reset and Pause at the bottom centre cover nothing. In the menus, the shoulders, Start and Select sit in the margins. □ and ✕ reach a little into the frame's lower right, but the title, the bottom-line text and the button legend stay clear.

Not tried yet: an HD pack, `Resolution=auto` (2560x1600), 16x filtering, and a 15-minute heat run. The results are in `build/tablet-check/<serial>/` (local, not in the repo).
