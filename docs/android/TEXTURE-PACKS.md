# HD texture packs on Android phones and tablets

Tricky Unbound can draw the game's textures from a community HD pack, as on PC and the Quest. The Android build (phones and tablets, one APK) uses a pack in an `hd` folder beside the game's files when one line in `SSX Tricky env.txt` turns it on: `OT_HD_AUTO=1`. No pack is included or downloaded: you use your own copy.

**Off by default, for now.** The pack has run on the Quest 3, but not yet on a phone or on the Galaxy Tab S6. Until it has, the line is shipped with a `#` in front of it. Without that line nothing changes, even with an `hd` folder there.

## 1. What the build does

At start, `DeviceSetup.java` looks for `Android/data/com.opentricky.phone/files/hd`. If that folder holds files, it sets:

- `XBOX_HD_TEXTURES` to that folder, **only with `OT_HD_AUTO=1`** in env.txt;
- `XBOX_HD_TEXTURES_MB`, the memory the pack may use, from the device's RAM:
- `XBOX_HD_TEXTURES_MAXDIM=512` under 9 GB: each texture at most 512 px (see the table).
| RAM (Android reports a little less) | Budget | Texture size | Example |
|---|---|---|---|
| 9 GB or more | 1024 MB | as the pack (up to 1024) | Galaxy S26 (12 GB) |
| 5 GB or more | 768 MB | at most 512 | Galaxy Tab S6 (6 GB; Android reports 5.3) |
| 3.5 GB or more | 384 MB | at most 512 | older phones |
| less | not used | - | `XBOX_HD_TEXTURES=<folder>` in env.txt still forces it |

Neither replaces what is already set, and the game reads `SSX Tricky env.txt` afterwards. So a line there wins: `XBOX_HD_TEXTURES=0` turns the pack off, `XBOX_HD_TEXTURES=<folder>` turns one on without `OT_HD_AUTO`, and `XBOX_HD_TEXTURES_MB=512` sets the budget. `XBOX_HD_TEXTURES_MAXDIM=0` keeps every texture at the pack's own size, and `=256` halves them again. Without an `hd` folder nothing changes and nothing is read.

Why these numbers:

- **The loader** (`nv2a_hdtex.c`, shared with PC and Quest) decodes the pack's BC7 files to RGBA8 with their mipmaps. That is about 1.4 MB for a 512x512 texture, and most of the pack is 512x512 or 512x256. On the Quest, the first race used 201 HD textures and **445 MB**. Past the budget, the least recently used HD textures are dropped and loaded again when they are seen (`tc_hd_budget`). A smaller budget costs reloading, not a crash.
- **Phones and tablets share their RAM with the GPU**, so the budget is app memory. On a 6 GB tablet with One UI, about 2-3 GB is safe for the app in front. The game and its renderer take several hundred MB of that, so 768 MB holds a race's textures with room left. 1024 MB is the loader's default, for 12 GB phones.
- Keeping BC7 compressed on the GPU would cut this about 4x. The Adreno 640 and newer have `GL_EXT_texture_compression_bptc`. But most entries need the PS2-to-Xbox colour factors applied first, so the files would have to be re-encoded offline. That is listed as later work in the research note.

- **The pack, measured** (the 1,807 files `hd_pack.sh` stages): 2 at 64 px, 13 at 128, 230 at 256, **1,375 at 512**, **187 at 1024**. Decoded with mipmaps, all of them come to **2.9 GB**, and the 187 at 1024 alone take 1.0 GB. At most 512, the 1024 ones start at their 512 level: **2.2 GB** for the whole pack, and a 1024 texture takes 1.4 MB instead of 5.6. Only a course's textures are in use at once (201 on the Quest's first race), so the cap mostly lets more of a course fit the budget, with fewer reloads. The levels under 512 are the pack's own, so only up-close detail on those 187 changes. `[HDTEX] on: ... budget 768 MB, size at most 512` in `SSX Tricky.log` shows it.
- **The Tab S6 without a pack** used 464 MB in a race (measured on the real tablet, Dec 19). With 768 MB for HD that is about 1.25 GB, well inside what a 6 GB tablet keeps for the app in front.

**Load time.** The files are decoded by worker threads while you play. The first time a course is seen, its textures change from the original to HD over the first second or two. Nothing waits for them.

**Storage.** The files the game uses from Bl4ckH4nd's pack are 1,807 files and **734 MB**. The whole extracted pack is 1.4 GB: the rest matches nothing on the Xbox disc. Leave room for them in the device's internal storage, beside the game's own files.

**Which pack.** The index built into the game (`port/assets/hdtex_index.txt`) maps 2,064 Xbox textures to **Bl4ckH4nd's PS2 pack** (`SSX Tricky.7z`, BC7 with mipmaps). SomberShroud's pack is the same upscale with a few extras, but it is sorted into folders, so it needs a merged index made on a PC (`port/tools/hdtex_index.py`). The research note covers this. Leonel Vidal's GameCube pack is not indexed.

**What stays original.** The pack's race HUD and menu pictures are not used (`XBOX_HD_TEXTURES_HUD=0` and `HdTexturesMenus=0`, as on PC). The shipped HD HUD (`HdHud`) is not available on Android: its folder is looked up next to a Windows path. It stays off in the Android `settings.ini`.

## 2. Getting a pack (links only)

The packs are other people's work. They state no licence, so they are never put in this repository or in an APK. Download one yourself, from its author's page:

- Bl4ckH4nd's HD remaster (PS2 / PCSX2), the pack the game's index is for: the GBAtemp thread [gbatemp.net/threads/660240](https://gbatemp.net/threads/660240/).
- SomberShroud's SSX Tricky (USA) HD textures (PS2 / PCSX2): [gbatemp.net/threads/ssx-tricky-usa-hd-textures.651251](https://gbatemp.net/threads/ssx-tricky-usa-hd-textures.651251/).

Check what you download before you open it, and extract it with your own archive tool on the PC.

## 3. Copying it to the phone or tablet

**With the helper (PC, USB debugging on, `adb devices` lists the device):**

```bash
SERIAL=<serial> port/android/hd_pack.sh "path/to/the/extracted/pack"
```

The path is the folder that holds `SSX Tricky` (or any folder down to `replacements`). The helper copies only the files the index names to `build/android-hd`, then `adb push`es them to `/sdcard/Android/data/com.opentricky.phone/files/hd` on the device that `SERIAL` names (its serial from `adb devices`). Without `SERIAL` it only stages, so it never pushes to the wrong device. If the pack folder has its own `hdtex_index.txt` (a merged pack), that index is used and copied too. `NO_PUSH=1` only fills the staging folder.

**By hand:**

1. On the PC, open the extracted pack down to `SSX Tricky/SLUS-20326/replacements`.
2. Connect the device by USB and pick *File transfer*. On the PC, open the device's internal storage, then `Android/data/com.opentricky.phone/files`. Since Android 11, the device's own file manager cannot write there, but a PC over USB can.
3. Make a folder `hd` there, and copy the **contents** of `replacements` into it, all 3,968 files (1.4 GB). The game finds the files whether they sit directly in `hd` or in `hd/replacements`.
4. Start the game: a phone uses the pack by itself. On a tablet, or if your `SSX Tricky env.txt` is from Alpha 1, remove the `#` before `OT_HD_AUTO=1` in that file first (it is in the same folder; add the line if it isn't there).
5. Check: the first lines of `SSX Tricky.log` say `[HDTEX] on: ... budget 768 MB` (or 1024). In a race, `[HDTEX]` lines report what loaded.

The folder only exists after the game has run once. Run it once first, or make `Android/data/com.opentricky.phone/files` yourself.

With the helper on a tablet, or with an env.txt from Alpha 1, do step 4 too: the helper copies the files but doesn't change env.txt.

**To remove it,** set `OT_HD_AUTO=0`, or delete the `hd` folder.

## 4. Tested and not tested

- Tested: the helper staged an extracted Bl4ckH4nd pack (1,807 files, 734 MB). The same loader and pack run on the Quest 3 (445 MB in a first race, 0 failures; research note).
- Not tested on a phone or tablet: the pack in the game, its memory there, the load time, or the RAM detection on real devices. A phone turns the pack on by itself all the same; set `OT_HD_AUTO=0` if a race gets slow or the game closes.
