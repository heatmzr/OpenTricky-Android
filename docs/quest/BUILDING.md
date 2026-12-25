# Tricky Unbound for Meta Quest: build and install

A native Quest app (Android ARM64, OpenXR, OpenGL ES 3.2) built from **your own** SSX Tricky (USA) Xbox disc. As with every OpenTricky build, the APK contains code translated from your copy of the game: keep it to yourself. What works and what is untested: [INSTALL.md](INSTALL.md). An early work log, kept as history: [DESIGN-STATUS.md](DESIGN-STATUS.md).

## What you need (Windows)

| | |
|---|---|
| MSYS2 | With the packages of the PC build: `pacman -S --needed mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-python-capstone mingw-w64-ucrt-x86_64-python-numpy mingw-w64-ucrt-x86_64-python-pillow mingw-w64-ucrt-x86_64-binutils` |
| Android SDK | build-tools (36 or later; the d8 in 34 crashes on SDL's classes) and a platform (`android.jar`, 32 or later) |
| Android NDK | r26 or later, and the SDK's CMake 3.22+: `sdkmanager "ndk;27.2.12479018" "cmake;3.22.1"` (`--sdk_root=` puts them on another drive) |
| JDK | 17 or later (`javac`, `keytool`) |
| Git Bash | Runs the script; MSYS2's bash works too |

SDL2 2.32.10 and the Khronos OpenXR loader 1.1.65 are downloaded into `build/quest-deps/` on the first build.

## Build

In Git Bash, from the repository folder:

```bash
export ANDROID_SDK=/c/path/to/Android/Sdk
export ANDROID_NDK=/d/path/to/ndk/27.2.12479018      # if not inside ANDROID_SDK
export ANDROID_CMAKE=/d/path/to/cmake/3.22.1          # likewise
export PYTHON=/c/msys64/ucrt64/bin/python.exe
export PATH=/c/msys64/ucrt64/bin:$PATH                # objdump for the translator
bash port/quest/build_quest.sh "/d/path/to/SSX Tricky (USA).iso"
```

Without an argument it uses the `game_files/default.xbe` of an earlier build. Optional settings:

- `QUEST_JOBS` (default 4): files compiled at once.
- `QUEST_OPTS`: extra CMake options for `port/build-quest/`.
- `ANDROID_BUILD_TOOLS`, `ANDROID_PLATFORM_JAR`: pick specific versions.

The result is `dist/quest/Tricky-Unbound-Quest.apk`, signed with a debug key the script makes once (`$HOME/.android/opentricky-quest.keystore`, or the file named by `OT_QUEST_KEYSTORE`). Keep that file: an update signed with another key does not install over the old app. Git Bash and MSYS2 can have different `$HOME` folders, so use the same shell each time, or name the file.

The downloads on the Releases page are signed with another key. To switch between a download and your own build, copy `Saves/` out first, then uninstall the old app: uninstalling deletes its folder.

## Install

1. Turn on developer mode for the headset (Meta Horizon app → Devices → Developer mode), connect it over USB and accept the debugging prompt in the headset. If the PC only sees "Reality Labs ... XRSP" devices and `adb devices` is empty, the headset is in Quest Link: leave Link and quit the Link app on the PC, then replug.
2. `adb install -r dist/quest/Tricky-Unbound-Quest.apk`
3. Copy your disc to the app's folder, either extracted (a `game` folder with `default.xbe` and `data`; it must be the whole game, because the folder is used even when an `.iso` is there too) or as the `.iso`:
   ```bash
   adb shell mkdir -p /sdcard/Android/data/com.opentricky.quest/files
   adb push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.quest/files/
   ```
   Start the app once first if `adb push` says the folder does not exist.
4. Start **Tricky Unbound** from *Unknown sources* in the app library.

## Files on the headset

All in `/sdcard/Android/data/com.opentricky.quest/files/`:

| | |
|---|---|
| `game/` or `*.iso` | Your disc |
| `SSX Tricky env.txt` | Headset, controller and renderer settings (written on first run; edit it with `adb pull` / `adb push`) |
| `settings.ini` | The PC settings file, Quest defaults written on first run |
| `Saves/` | Saved games |
| `SSX Tricky.log` | The log; live with `adb logcat -s OpenTricky OpenTrickyXR` |
| `designs/` | Your outfit, board and colour designs ([DESIGNS.md](DESIGNS.md)) |

The `.iso` takes about 75 s to push over USB (3 GB at about 38 MB/s). The game reads it in place; extracting it gives no speed benefit.

## Testing without wearing it

`adb shell am broadcast -a com.oculus.vrpowermanager.prox_close` keeps the headset awake and rendering while it is off your head, until it restarts. `... automation_disable` undoes it. The Touch controllers still sleep, so the game sits at its intro: scripted input (`XBOX_INPUT_AUTOPRESS`) does not get it into a race on its own yet.

## When something is wrong

- **Black or no picture**: look in the log for `[XR]` lines (session, swapchain format) and `[GL] ... shader failed`.
- **Crash**: `adb logcat -d | grep -A40 "Fatal signal"` gives the backtrace. Map `libmain.so` offsets with `llvm-addr2line -f -i -e port/build-quest/libmain.so 0x...`. For translated-game functions (`sub_XXXXXXXX`), the fault address minus the `guest block ... at` base in the log is the Xbox address.
- **Build options**: `OT_FAST_MEMCHECK` stays OFF on Quest. ON crashes race loads (DESIGN-STATUS, "Fixed on device"). Changing it in an existing `port/build-quest/` needs `-DOT_FAST_MEMCHECK=OFF` (CMake caches the old value).
- **Colours washed out or too dark**: note the swapchain format in the `[XR] screen swapchain` line and report it.
- **Flat window instead of VR**: `OT_XR=0` is set, or the log says `OpenXR unavailable`.
- **Controls**: the map is in [CONTROLS.md](CONTROLS.md); thresholds are the `OT_VR_*` lines of `SSX Tricky env.txt`.
