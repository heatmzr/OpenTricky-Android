# Installing a release on a phone or tablet

You need:
- an arm64 phone or tablet with Android 10 or later;
- about 3 GB free;
- a disc image (`.iso`) of your own *SSX Tricky* Xbox disc, USA release. If its name ends in `.xiso`, rename it to
  end in `.iso`: the app looks for that ending.

No game files come with the app.

## 1. Install the app

1. Download `OpenTricky-Android-<version>-phone.apk` from
   [Releases](https://github.com/heatmzr/OpenTricky-Android/releases).
2. Open it on the phone. Android asks you to allow installs from your browser or file manager: allow it once.
3. Start **SSX Tricky (OpenTricky)** once, then close it. This creates the app's folder.

The release lists each APK's SHA-256 checksum, if you want to check your download.

## 2. Copy your disc image to the phone

Copy the disc image into the app's folder:

```
Android/data/com.opentricky.phone/files/
```

There are two ways to do it:
- **With a USB cable:** connect the phone to a computer, choose "File transfer" on the phone, and copy the
  `.iso` into that folder.
- **With adb** (from Android's [platform-tools](https://developer.android.com/tools/releases/platform-tools), with USB debugging on):
  ```
  adb push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.phone/files/
  ```

Some phones hide `Android/data` from their own file manager app, so copying from a computer is the easiest
way.

## 3. Play

Start the app. It finds the disc image and starts the game. Touch controls appear on screen; connect a
controller (such as a DualSense) over Bluetooth to play with a pad instead. See
[TOUCH-CONTROLS.md](TOUCH-CONTROLS.md).

- **Settings:** `files/settings.ini` in the same folder.
- **Saves:** `files/Saves`. Saves are kept when you update the app, as long as you install the new
  release over the old one.
- **Less space:** see below.

## Less space (optional)

The disc image takes about 3 GB. A trimmed game folder takes about 1.5 GB: the DVD extras' videos are cut to
a second each, and the Trick Book shows one picture per rider. Everything else stays as it is. You make it on a computer with
[Python 3](https://www.python.org/downloads/) and adb:

1. On the [Releases](https://github.com/heatmzr/OpenTricky-Android/releases) page, download **Source code (zip)**
   of the same release and unzip it.
2. Open a terminal in the unzipped folder (on Windows, `py` may be the name instead of `python`):
   ```
   python port/android/tv/trim_game.py "path/to/SSX Tricky (USA).iso" game-small --keep-intro --no-pack
   ```
   Don't leave out `--no-pack`: with packed sound files the phone app stops at the start.
3. Delete any older `game` folder in the app's folder, then copy the new one there as `game`:
   ```
   adb push game-small /sdcard/Android/data/com.opentricky.phone/files/game
   ```
4. Start the game. Once it runs, you can delete the `.iso` from the phone.

## Problems

Open an issue on [GitHub](https://github.com/heatmzr/OpenTricky-Android/issues) with your phone model and
Android version. Please don't attach game files or builds.
