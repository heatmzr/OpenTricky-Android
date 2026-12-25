# Building and installing Tricky Unbound on an Android phone

For personal use only. The APK you build contains code translated from **your own** SSX Tricky (USA) Xbox disc. Please don't share your build: point people to the [Releases page](https://github.com/heatmzr/Tricky-Unbound/releases) instead. Never share or upload the game files.

## Build

### What you need

The build runs in a bash shell: Git Bash or MSYS2 on Windows, or any shell on Linux.

- **Android SDK** with:
  - NDK 27.2 (`ndk;27.2.12479018`; r26 or later should work);
  - CMake 3.22.1 (`cmake;3.22.1`);
  - build-tools 36 or later (36.1.0 was used);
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

The result is `dist/android/Tricky-Unbound-Phone.apk`. Its package is `com.opentricky.phone`, so it can be installed beside the Quest app.

Options:

- The build folder is `port/build-android`.
- `PHONE_JOBS` sets how many files compile at once (default 4).
- After you update the source, the script translates the game again by itself when the translation has changed. `GEN_REGEN=1` translates it again anyway; `GEN_REGEN=0` keeps what is there, even if it doesn't match.
- **The signing key:** on the first build, the script makes its own key, `$HOME/.android/opentricky-android.keystore`. `OT_ANDROID_KEYSTORE` picks another file. Back the key up (see [The signing key](#the-signing-key-back-it-up)).

## Install (phone connected with USB debugging on)

On the phone: *Settings → About phone → Software information*, tap *Build number* 7 times, then *Developer options → USB debugging* on. Connect the cable and allow the PC.

```powershell
adb install -r "dist/android/Tricky-Unbound-Phone.apk"
```

Start the game once, so its folder exists, and close it. Then copy your disc image into that folder:

```powershell
adb push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.phone/files/
```

A file named `.xiso` works too. Don't push the build's own `game_files` folder: it holds only the three files the build needs, not the game. If the push fails with `remote secure_mkdirs failed`, adb was not allowed to make a folder under `Android/data`: start the game once so that the folder exists, then push again.

A `game` folder with the whole extracted disc works too (see *Less space* below). When there is both a `game` folder and an `.iso`, the folder is used, unless it clearly isn't the whole game (no `data/fonts/title.ffn`). Alpha 1 always uses the folder: delete one that isn't complete.

**Less space:** the disc image is 3,012 MB; the extracted folder is 2,872 MB. Without the DVD extras' videos (they play about a second, then return to the menu) it is about 1.5 GB. Make that folder from your own disc on the PC, then push it as `game`:

```powershell
python port/android/tv/trim_game.py "SSX Tricky (USA).iso" build/android-game/game --keep-intro --no-pack
```

If the phone already has a `files/game` folder, delete it first, so that no old files stay behind. Saves are in `files/Saves`, not in it.

```powershell
adb shell rm -rf /sdcard/Android/data/com.opentricky.phone/files/game
```

Android may not let adb push make folders inside an app's folder, so make them first (Git Bash, from the repository):

```bash
D=/sdcard/Android/data/com.opentricky.phone/files
MSYS_NO_PATHCONV=1 adb shell "mkdir -p $(cd build/android-game && find game -type d | sed "s|^|$D/|" | tr '\n' ' ')"
MSYS_NO_PATHCONV=1 adb push build/android-game/game $D/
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

Tested on a Snapdragon (Adreno) phone and a Galaxy Tab S6, and in the Android 14 emulator. Mali, Exynos and Tensor GPUs haven't been tried. The README lists what works and what is still in progress.

### Running it in the Android Emulator

- **Make the device:** an x86_64 Android 14 (API 34) Google APIs image with the SDK's `avdmanager`, for example at 1080x2340 and 420 dpi.
- **Start it:** `emulator -avd <name> -gpu host -memory 4096`. It needs about 5 GB of memory.
- **Install the game:** the APK and your disc image, as on a phone. After a start, the app's files folder can take a minute or two to become readable.
- **Save before closing:** run `adb shell sync` before `adb emu kill`, or files pushed just before are lost.
- The emulator has only OpenGL ES 3.1. The app falls back to it on its own; `OT_PHONE_GLES_MINOR=1` in env.txt asks for 3.1 from the start. The game runs at a few frames a second there: enough to check that things work, not how fast they are.

### The signing key: back it up

The first build makes a signing key at `$HOME/.android/opentricky-android.keystore` (on Windows, `C:\Users\<you>\.android\`). `OT_ANDROID_KEYSTORE` picks another file. The key is kept outside the repository and outside `build/`, so a clean build never replaces it.

- Android only installs an update signed with the same key. With a different key it refuses the update, and the only way out is to uninstall, which deletes your saves.
- Keep a copy of the file somewhere safe.
- Never put the key in the repository.
