# Installing a release on a phone or tablet

You need:
- an arm64 phone or tablet with Android 10 or later;
- about 3 GB free;
- a disc image (`.iso` or `.xiso`) of your own *SSX Tricky* Xbox disc, USA release. Alpha 1 finds only a name
  ending in `.iso`: rename the file for it.

No game files come with the app.

## 1. Install the app

1. Download `Tricky-Unbound-<version>-phone.apk` (for example `Tricky-Unbound-alpha.2-phone.apk`) from
   [Releases](https://github.com/heatmzr/Tricky-Unbound/releases).
   The simplest way is the phone's own browser.
2. Open the downloaded file on the phone. Android asks you to allow installs from your browser or file manager:
   allow it once.
3. Start **Tricky Unbound** once, then close it. This creates the app's folder.

The release lists each APK's SHA-256 checksum, if you want to check your download.

**Updating from Alpha 1:** download the new APK and open it the same way; Android installs it over the old one. Don't
uninstall first: that deletes your saves and the disc image. Afterwards the app is called **Tricky Unbound** instead of
*SSX Tricky (OpenTricky)*. It is the same app, with the same folder.

## 2. Copy your disc image to the phone

Copy the disc image into the app's folder:

```
Android/data/com.opentricky.phone/files/
```

There are two ways to do it:
- **With a USB cable:** connect the phone to a computer, choose "File transfer" on the phone, and copy the
  disc image (`.iso` or `.xiso`; Alpha 1 finds only `.iso`) into that folder.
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
  release over the old one. **Uninstalling the app deletes your saves and the disc image**: copy the `Saves`
  folder to a computer first.
- **Less space:** see below.

## Less space (optional)

The disc image takes about 3 GB. A trimmed game folder takes about 1.5 GB: the DVD extras' videos are cut to
a second each, and the Trick Book shows one picture per rider. Everything else stays as it is. You make it on a computer with
[Python 3](https://www.python.org/downloads/):

1. On the [Releases](https://github.com/heatmzr/Tricky-Unbound/releases) page, download **Source code (zip)**
   of the same release and unzip it.
2. Open a terminal in the unzipped folder (on Windows, `py` may be the name instead of `python`):
   ```
   python port/android/tv/trim_game.py "path/to/SSX Tricky (USA).iso" game-small --keep-intro --no-pack
   ```
   Don't leave out `--no-pack`: with packed sound files the phone app stops at the start.
3. If the app's folder already holds a `game` folder, delete that one first (your saves are in `Saves`, not in it).
4. Rename `game-small` to `game`. With a USB cable and "File transfer", copy it into the app's folder, so that
   `files/game/default.xbe` is there. (With adb, see "Less space" in [BUILDING.md](BUILDING.md): the folders have
   to be made first.)
5. Start the game, then look in `SSX Tricky.log` in the same place. If it says `Game disc: the extracted files in`,
   the folder is in use and you can delete the `.iso` from the phone. (Alpha 1 always uses the folder.)

## Problems

See [Help and bugs](../../README.md#help-and-bugs) in the README. Say which phone model and Android version
you have. Please don't attach game files or builds.
