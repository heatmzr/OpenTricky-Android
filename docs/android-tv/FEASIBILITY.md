<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->

# OpenTricky on a Chromecast with Google TV 4K (GZRNL): can it run?

Written 2026-12-18, before any test on the device. Numbers marked *est.* are estimates; the
ones to measure on the device are listed at the end.

## Verdict

**Probably yes, but not at the phone's quality.** The CPU is about as fast as a Switch at its stock
clock, where the game has never been timed (the Switch build overclocks to 1785 MHz for 60 fps).
The GPU is the weakest part: roughly the original Xbox's pixel rate, so it has to render at a low
resolution. Memory is enough, and storage too with the trimmed game data (1.6 GB instead of 3.0). Worth building and trying: the TV build defaults to
720p and nothing extra, and the first test on the device decides.

## The device

| | Chromecast with Google TV 4K | Galaxy S26 (phone build) | Quest 3 | Switch (OpenTrickyNX) |
|---|---|---|---|---|
| CPU | 4x Cortex-A55 @ 1.9 GHz (in-order) | Snapdragon 8 Elite-class | XR2 Gen 2 (A78-class) | 4x A57 @ 1.02 GHz stock, **1.785 GHz as the port sets it** |
| Geekbench 5, 1 core | **~143** (multi ~500) | ~2000+ | ~1100 | ~150 at 1.02 GHz, ~260 at 1.785 GHz *est.* (A57 ~145/GHz) |
| GPU | Mali-G31 MP2 @ 650 MHz: ~1.3 Gpixel/s, ~20 GFLOPS | Adreno 8xx | Adreno 740 | Maxwell 256 cores @ 768 MHz: ~390 GFLOPS |
| RAM | 2 GB (about 0.8-1 GB left for a game in front) *est.* | 12 GB | 8 GB | 4 GB |
| Free storage | 4-5 GB | lots | lots | SD card |

## CPU

- The game is CPU-bound (`ot_switch_nx.c`). It runs a fixed 60 game steps a second: the steps must
  keep up or the game runs slow; the pictures may drop below 60.
- Three busy threads (game, renderer/pump, audio) fit four cores; the limit is one core's speed,
  the game thread's.
- One A55 core at 1.9 GHz ≈ one A57 at ~1.0 GHz (Geekbench 143 against ~150). That is the Switch
  **without** its overclock. The Switch build's 60 fps races were measured at 1.785 GHz, which is
  ~1.8x faster than this. At the stock clock nobody has timed it.
- So: 60 game steps a second is possible but not sure; full 60 fps pictures are unlikely.
  *Est.* 30-60 fps in races, slower where the PC build is slowest too (rider collisions, Snowdream).
- Phone/Quest by comparison have 7-14x the single-core speed: no number from them carries over.

## GPU

- The original Xbox drew ~0.93 Gpixel/s at 640x480. The Mali-G31 MP2 has ~1.3 Gpixel/s, and the
  renderer adds shader work (the NV2A's combiners in GLSL).
- 1080p is 6.75x the Xbox's pixels and 4K is 27x: **not** for this GPU. 720p (3x) is the default
  here, 1080p a setting to try. The TV still gets a 1080p/4K signal, scaled up by the device.
- No SMAA, soft shadows, texture filtering or HD packs (the GLES renderer has none of the first
  two anyway).

## Memory

- The game: the Xbox's 64 MB, the translated code (`libmain.so`, ~100 MB *est.* unpacked), GL
  textures at the Xbox's sizes (tens of MB). *Est.* 300-450 MB in all.
- Android TV 12 on 2 GB keeps ~0.8-1 GB for the app in front, so it fits. An HD pack (734 MB)
  would not: the TV build bundles none, and `DeviceSetup` already refuses one under 3.5 GB of RAM.

## Storage

The TV build installs a **trimmed** game folder, made by `port/android/tv/trim_game.py` from the disc:
the DVD extras' videos and the intro movie become 1-second stubs (same EA MPC format, so the game
plays a second and returns; the sound header's sample count is cut to match, or the game would hold
the last frame for the original length). The intro stub was seen working on the emulator. Which files: the Extras menu's videos, whose names sit together in
`default.xbe` (`evolve`, `charactr`, `tracks`, `tricks`, `music`, `audio`, `cv_<rider>`, `nbapromo`,
`sled2pr`), plus `ssxintro`. Everything a race or menu loads stays: the EA logo, rider ranking videos
(`rr_*`), rider pictures (`video/tb`), jumbotron/course videos (`*.xss`), all sound, models, textures.
(`port/src/extras_off.c` and `d3d8_extras_off.c` are about graphics effects, not the DVD extras.)
No texture pack.

| | Before (whole disc) | After (trimmed) |
|---|---|---|
| Video | 1683 MB | 295 MB (19 stubs, ~0.5 MB each) |
| Audio (music 435, speech 461, jukebox 262, other 29) | 1187 MB | 1187 MB |
| Models, characters, textures, the rest | 142 MB | 142 MB |
| **Game data** | **3012 MB** | **1624 MB** (−1388 MB, −46%) |
| APK + unpacked libraries | ~117 MB | ~117 MB |
| **On the device** | **~3.1 GB** | **~1.75 GB** of the 4-5 GB free |

Not trimmed, though large: `jukebox.big` (262 MB, the music menu's songs) and `speech.big`
(461 MB, rider voices and the announcer) are heard in races.

## To measure first on the device

1. `XBOX_PERF=1` and `XBOX_SHOW_FPS=1` in `SSX Tricky env.txt`: the game thread's ms per step in a
   race. Under 16.7 ms = full speed.
2. Frame rate at `Resolution=1280x720` and `1920x1080`.
3. `adb shell dumpsys meminfo com.opentricky.tv`: memory in a race.
4. Heat over a few races (no fan; the S905D3 throttles).

Sources: [Geekbench 5, "Google Chromecast 4K"](https://browser.geekbench.com/v5/cpu/baseline/21033432),
[Chromecast Google TV 4K, Android 12](https://browser.geekbench.com/v5/cpu/baseline/21872900),
OpenTrickyNX's `docs/switch.md` and `port/src/posix/ot_switch_nx.c` (clocks, 60 fps at 1785 MHz), the disc's file
sizes read from `SSX Tricky (USA).xiso.iso`.
