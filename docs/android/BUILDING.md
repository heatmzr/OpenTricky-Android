# Building and installing OpenTricky on an Android phone

For personal use only. The APK contains code translated from **your own** SSX Tricky (USA) Xbox disc. Never share the APK or the game files, and never upload them anywhere.

## Build

### What you need

The build runs in a bash shell: Git Bash or MSYS2 on Windows, or any shell on Linux.

- **Android SDK** with:
  - NDK 27.2 (`ndk;27.2.12479018`; r26 or later should work);
  - CMake 3.22.1 (`cmake;3.22.1`);
  - build-tools 34 or later (36.1.0 was used);
  - platform `android-34`.

  Install them with Android Studio's SDK Manager or with `sdkmanager`.
- **A JDK**, 17 or later (21 was used).
- **Python 3** with three packages:

  ```bash
  pip install capstone numpy pillow
  ```

- **objdump** on the `PATH`, which the translator uses. It is part of binutils: in MSYS2, `pacman -S mingw-w64-ucrt-x86_64-binutils`, then `export PATH=/c/msys64/ucrt64/bin:$PATH`. On Linux, install the `binutils` package.

- **Your own SSX Tricky (USA) Xbox disc image** (`.iso`, 3,012,493,312 bytes).
- **About 1 GB of free disk space** for the build, plus room for the disc image.
- **An internet connection on the first build**, which downloads SDL 2.32.10 from GitHub.

### Building

Point the script at the SDK. The NDK, CMake, build-tools and platform are then found inside it: the newest of each. `ANDROID_NDK`, `ANDROID_CMAKE`, `ANDROID_BUILD_TOOLS` and `ANDROID_PLATFORM_JAR` pick others. `JAVA_HOME` picks the JDK; without it, the `javac` on the `PATH` is used. `PYTHON` picks the Python; the default is `python3`.

```bash
export ANDROID_SDK="$HOME/Android/Sdk"        # Windows: export ANDROID_SDK="/c/Users/<you>/AppData/Local/Android/Sdk"
export JAVA_HOME="/path/to/jdk"               # optional
bash port/android/build_android.sh "/path/to/SSX Tricky (USA).iso"
```

On the first build, give the disc image. The script copies `default.xbe` from it into `game_files/`, then translates the game into C (`port/src/recomp/gen/`, about 50 MB). The translation takes a few minutes. The first compile of the translated code into the APK takes much longer, often half an hour or more. Later builds compile only what changed, and the `.iso` argument can be left out once `game_files/default.xbe` exists.

The result is `dist/android/OpenTricky-Phone.apk`. Its package is `com.opentricky.phone`, so it can be installed beside the Quest app.

Options:

- The build folder is `port/build-android`.
- `PHONE_JOBS` sets how many files compile at once (default 4).
- `PHONE_REGEN=1` translates the game again. When `gen/` is empty, it is translated anyway. When `gen/` already exists (for example from a Quest build in the same tree), it is kept, even if the script thinks it may be out of date.
- **The signing key:** on the first build, the script makes its own key, `$HOME/.android/opentricky-android.keystore`. `OT_ANDROID_KEYSTORE` picks another file. Back the key up (see [The signing key](#the-signing-key-back-it-up)).

## Install (phone connected with USB debugging on)

On the phone: *Settings → About phone → Software information*, tap *Build number* 7 times, then *Developer options → USB debugging* on. Connect the cable and allow the PC.

```powershell
adb install -r "dist/android/OpenTricky-Phone.apk"
```

Start the game once, so its folder exists, and close it. Then copy your disc image into that folder:

```powershell
adb push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.phone/files/
```

The file's name must end in `.iso`: rename a `.xiso` file first. Don't push the build's own `game_files` folder: it holds only the three files the build needs, not the game. If the push fails with `remote secure_mkdirs failed` (adb not allowed to make folders under `Android/data`, seen on an emulator), make the folder first with `adb shell mkdir -p`, then push again.

A `game` folder with the whole extracted disc works too (see *Less space* below). When there is both a `game` folder and an `.iso`, the folder is used, even if it is incomplete: delete a `game` folder that doesn't hold the whole game.

**Less space:** the disc image is 3,012 MB; the extracted folder is 2,872 MB. Without the DVD extras' videos (they play about a second, then return to the menu) it is about 1.6 GB. Make that folder from your own disc on the PC, then push it as `game`:

```powershell
python port/android/tv/trim_game.py "SSX Tricky (USA).iso" build/android-game-small --keep-intro --no-pack
```

If `files/game` is already there, delete it on the phone first: adb would put the new folder inside it.

```powershell
adb push build/android-game-small /sdcard/Android/data/com.opentricky.phone/files/game
```

Keep `--no-pack`: the phone and tablet builds cannot read packed sound archives, and the game stops at the start with them. Packing is for the 32-bit TV build.

Saves (`files/Saves`) are not touched. Delete the `.iso` from the device yourself, once the game has started from the folder.

Over USB in Windows Explorer, the same folder is *Internal storage\Android\data\com.opentricky.phone\files*.

Logs:

```powershell
adb logcat -s OpenTricky SDL
```

The game also writes the log to *SSX Tricky.log* in the files folder.

## Status

### Tested on the PC (2026-12-18)

- The APK builds cleanly with NDK 27.2, arm64-v8a, `OT_PHONE=ON`.
- The APK is signed, and its contents are as expected: `libmain.so`, `libSDL2.so` (with the HIDAPI driver's Java entry points), the dex, `settings.ini`, env.txt and 88 resources. The four link-time wraps are in `libmain.so`.
- The Quest configuration still configures with `OT_PHONE` OFF (its default): `OT_XR=1`, the OpenXR sources, `SDL_HIDAPI` OFF, and none of the phone files or wraps. The Quest APK itself was not rebuilt here.
- The touch logic (`port/android/tests/test_touch.c`, the real `ot_touch.c` built with gcc), checked in a test run:
  - every race control is inside the safe area, at least 48 dp, with no overlaps and none in the HUD's top quarter;
  - Jump: hold and release; a cancel by drag sends L3;
  - grabs: the middle gives all four; a seam gives the pair; a slide L1→R2 gives the diagonal pair; grab + Boost;
  - the stick: direction, the rescaled dead zone, the D-pad past half way, stick and Jump at once;
  - the shove swipe; Back pausing in a race and backing out in menus;
  - the menu D-pad;
  - hiding with a controller, a touch bringing the overlay back, controller use hiding it again;
  - the editor moving a control, no game input while editing, saving.
- The overlay's shaders compile (`glslc`).
- The layout pictures are drawn from the real layout code.

### Tested in the Android Emulator (2026-12-18)

This used a virtual phone the size of the S26: 1080x2340, 420 dpi, Android 14, x86_64 with ARM translation. The emulator only has OpenGL ES 3.1. When the game's ES 3.2 context fails, the app falls back to ES 3.1 on its own and relabels the shaders as 3.1 plus `GL_EXT_shader_io_blocks`, the one 3.2 feature they use (`ot_phone.c`). `OT_PHONE_GLES_MINOR=1` in env.txt asks for 3.1 from the start. A phone with ES 3.2 is not affected. The game runs at a few frames a second there, so this checks function and looks, not speed.

What was seen:

- The app starts, copies its files, finds the ISO, and creates the GL context.
- The title, menus and a race all render. Races fill 2340x1080 (aspect 2.1667). Menus and the course intro are in the centred 4:3 frame.
- The overlay draws over the game. It switches from the menu layout to the race layout at the countdown.
- The menus can be driven entirely by touch: Start, ✕ through mode, rider, difficulty and course, to the start gate.
- The race HUD against the controls (see TOUCH-CONTROLS.md, The HUD). This led to moving ✕, ○ and □ off the Tricky gauge, and Start/Select/Edit into the menu margins.
- Found: the button pictures never loaded off Windows. That is fixed in the shared `nv2a_btnicons.c`: after the fix the title's prompt shows the PS2 ✕.
- After the layout change: the menu layout has Start, Select and Edit in the side margins, and the margin Start skips the intro. The new race layout was checked against the real HUD screenshot, not live.
- Found: the emulator's keyboard (`qwerty2`) counted as a controller, so auto mode hid the overlay. Fixed in `ot_phone.c`: only a device with a real left stick counts, so keyboards and TV remotes no longer hide the touch controls. Not yet re-checked on the emulator.

Developer notes for running it yourself:

- **Make the device:** create an x86_64 Android 14 (API 34) Google APIs image with the SDK's `avdmanager`, at 1080x2340 and 420 dpi.
- **Start it:** `emulator -avd <name> -gpu host -memory 4096`. It needs about 5 GB of memory.
- **Install the game:** install the APK, then push your disc image into the app's files folder, as on a phone.
- **Save before closing:** run `adb shell sync` before `adb emu kill`, or the files pushed just before are lost.
- **Wait for the folder:** after boot, the app's files folder can take a minute or two to become readable.

- Not yet seen in the emulator: hiding the controls during videos, with a tap to skip (in the APK of 20:25; the PC test covers the logic).

### The signing key: back it up

The first build makes a signing key at `$HOME/.android/opentricky-android.keystore` (on Windows, `C:\Users\<you>\.android\`). `OT_ANDROID_KEYSTORE` picks another file. The key is kept outside the repository and outside `build/`, so a clean build never replaces it.

- Android only installs an update signed with the same key. With a different key it refuses the update, and the only way out is to uninstall, which deletes your saves.
- Keep a copy of the file somewhere safe.
- Never put the key in the repository.

### Still to try on the phone

- Pull out headphones, or take a call, in the middle of a race. The game should pause or carry on cleanly, not hang or go silent for good. The SSX 3 phone port lists audio interruptions as a known trouble spot.

### On the S26 (2026-12-18, first run)

- Installed over USB: Android 17, 1080x2340. Play Protect asks for a fingerprint the first time, because the APK is self-signed; that is expected.
- The disc image (3,012,493,312 bytes) was copied in 256 MB pieces and joined on the phone, because a single `adb push` broke when the phone's USB mode was changed mid-copy. The size matches.
- The user reports that it "runs really good". Not yet measured from the PC: the frame rate, the display mode, the log. The controller has not been tried yet.

### Not yet tested on the phone

Each item needs the S26:

1. The app starts; the files folder, `settings.ini` and env.txt are created; the game finds the disc.
2. Picture: 2340x1080, 19.5:9 3D, menus framed at 4:3, nothing cut by the camera hole, immersive with no bars.
3. 60 Hz display mode taken (`adb shell dumpsys display | findstr mActiveMode`); smoothness; heat and battery over a few races.
4. The overlay draws over the picture with no glitch in the game's own image (GL state restored).
5. Touch: everything in the PC test list, by hand: multi-touch, the floating stick's feel, grabs while steering, tweaks and Ubers.
6. Haptics feel right on the S26 (tick, click, heavy); the game's rumble on the phone.
7. The race HUD is not covered (`XBOX_HUD_TRLOG=600`, a screenshot).
8. Race and menu layouts switch at the right moments; the pause menu works from the race layout.
9. Back gesture pauses; edge swipes over the controls do not leave the game.
10. DualSense over USB: the permission prompt, buttons, triggers, rumble, light bar, player light; the overlay hides.
11. DualSense over Bluetooth: buttons, triggers, rumble through Android; the overlay hides; touching brings it back.
12. Suspending and resuming the app (home, back in).
