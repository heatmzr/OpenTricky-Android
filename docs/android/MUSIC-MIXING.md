<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->
# Your own music with the game (Android phone build)

Lets the game's sound work alongside a music app on the phone, such as Spotify or YouTube Music. Full integration with those apps is impossible: the game cannot read or change another app's stream. Mixing is the aim:

- the effects, the riders' speech and the announcer play over your music;
- the game's own soundtrack steps aside while your music plays;
- going Tricky still feels like an event.

Code: `port/src/android/ot_audio_mix.c` (native, reads and sets the game's mixer) and `port/android/java/com/opentricky/phone/AudioMix.java` (Android's side). Two hook lines join them to the phone build: one in `ot_phone.c` (once per frame) and one in `posix.cmake` (the source list). The shared audio backend has one optional output hook (`xa2_output_hook` in `xboxrecomp/src/apu/apu_xaudio2.c`), which only the phone build sets, so the Quest and PC builds sound exactly as before.

## Settings (`SSX Tricky env.txt`)

| Setting | Default | What it does |
|---|---|---|
| `OT_MUSIC_MODE` | `auto` | `auto`: the game's music plays while no other app plays music. Once one does, the game's music fades out over a third of a second, and fades back when your music stops. `mine`: the game's music is always down. `game`: the game's music always, and a music app is paused when the game starts (the game takes audio focus). |
| `OT_MUSIC_GAME_LEVEL` | `0` | How much of the game's soundtrack stays under your music, from 0 to 1 (`30` also means 0.3). |
| `OT_TRICKY_MUSIC` | `duck` | Going Tricky while your music plays. `duck`: Android turns your music down, and the game's Tricky music plays, until the Tricky run ends. `pause`: the game holds the audio focus for the Tricky run, so Android pauses your music app, and gives it back afterwards; Android then tells that app it may go on. `off`: nothing happens. |
| `OT_TRICKY_DUCK_MAX` | `12` | The longest duck or pause, in seconds. |
| `OT_MUSIC_MENUS` | `pause` | In `auto` mode, the game holds the audio focus once in each stretch of menus and course loading, so Android pauses your music app and the game's menu music plays there. The focus is given back when the ride starts, and Android tells that app, and only that app, it may go on. Nothing is taken if no music plays. If you start your music again by hand in a menu, it is left alone. `play`: never paused. Without a line in the file, Options → Extras → Music in menus chooses: Pauses or Plays on. |
| `OT_MUSIC_BOOST_DB` | `12` | The phone has one volume for both your music and the game. So in a race, while your music plays, the game's own sound (effects, speech, announcer) is raised toward a steady loudness, up to this many dB. It rises slowly and falls quickly, with a limiter so nothing clips. It goes back to exactly the game's sound between races or when your music stops. `0` turns it off. |
| `OT_MUSIC_MODE=off` | | Turns all of this off: no audio focus, nothing written to the game, the Java side not even called. The game is exactly as before this feature. |
| `OT_MUSIC_OWN` | unset | How the game tells its own player apart in Android's list of what is playing. Android hides which app each player belongs to, the game's own included. Unset: one listed player is taken to be the game's while it is in front. `newest`: the newest player at the start is taken to be the game's, which still notices your music if Android leaves the game's own player out of the list. Try `newest` only if the log shows `[mix] players: 1 media playing` while your music plays. |
| `OT_MIX_TEST_TRICKY` | unset | For testing only. N gives a pretend Tricky moment N seconds after the start, 6 s long, so the duck can be checked without filling the meter. |

The defaults need no setup. With no music app playing, the game sounds exactly as before.

If anything here misbehaves with your music app, `OT_MUSIC_MODE=off` puts the game back exactly as it was. `game` is not "unchanged": it pauses a music app.

## Findings

### 1. Audio focus today

- The game's sound is one SDL2 audio device: `xa2_init` in `xboxrecomp/src/apu/apu_xaudio2.c`, 48 kHz stereo, opened once.
- On Android, SDL 2.32 picks OpenSL ES first, then AAudio, then Java `AudioTrack`. None of them set a usage, so the stream is a `STREAM_MUSIC` / `USAGE_MEDIA` player.
- **SDL never requests audio focus.** Neither `SDLActivity`, `SDLAudioManager` nor the native drivers call `requestAudioFocus`, and `PhoneActivity` doesn't either.
- So today, music from another app keeps playing when the game starts, and the two simply play over each other: the game's soundtrack clashes with yours. A music app started later doesn't stop the game either, because the game holds no focus to lose.
- Because the game's stream is "media", the volume keys move the game and your music together (both are media volume).

What was chosen, and why:

- **No focus by default.** That keeps today's "both play" behaviour, which is what someone who starts Spotify on purpose wants. Taking `AUDIOFOCUS_GAIN` would pause their music every time the game opens.
- **`USAGE_GAME` only on our own requests** (the focus requests and the latency probe). SDL's stream can't be relabelled without changing SDL, which the Quest build shares, and it's not worth it: usage GAME mainly affects routing and volume keys, and keeping both on media volume is right for mixing.
- **Losing focus.** The game holds focus only in `game` mode, during a duck, or while it pauses your music (menus, Tricky `pause`). Losing it changes nothing in the game; the game's sound is never paused for it. When the app goes to the background, SDL already pauses the audio, and `AudioMix` gives back any focus it holds, so a music app the game paused may go on.
- **Hooks.** `SDLActivity` has no audio-focus hooks. `AudioMix` registers its own activity-lifecycle callbacks, so `PhoneActivity.java` stays unchanged.

### 2. The game's mixer ("my music" mode)

The game has a full volume system. The XBE holds its Sound options ("Music Volume", "SFX Volume", "PA Volume", "Character Speech Volume", "Master Volume", and sound modes such as "Speech/SFX Only"). Reading the translated code gives the mixer below.

Where the volumes live:

- The sound manager is at `[0x1F82F4]`.
- It has seven channels, 12 bytes each, starting at `+0x3ABC`.

| Channel | 0 | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|---|
| | master | music | PA (announcer) | character speech | SFX | jukebox (menu music) | Uber |
| level table | (none) | `0x1C1C5C` MUSICLEVEL | `0x1C1C64` PASPCHLEVEL | `0x1C1C60` CHARSPCHLEVEL | `0x1C1C58` SFXLEVEL | `0x1C1C68` JUKEBOXLEVEL | `0x1C1C6C` UBERLEVEL |

How a channel's volume is built:

- `+0` is the player's setting. The Sound options screen reads it with `0x10E170` and sets it with the setter `0x10E050`.
- `+4` is that setting × the channel's level. The level table is reset to 1.0 by the course config loader `0x110AC0`, then read from the config (`SFXLEVEL`, `MUSICLEVEL`, … /100; `INTRODUCK` is the game's own duck under intro speech).
- `+8` is `+4` × the channel's fade (`+0x3B1C + 4·ch`). This is the value the sounds use. The fades (`0x10E280`) recompute `+8` from `+4`.
- The music stream's volume (`+0x3B10`, in `0x11443B`) follows channel 1. In an Uber or Tricky run it follows channel 6 instead (`0x11442F`).

The chosen way to turn the game's music down:

- Only the level-table entries of channels 1, 5 and 6 are changed, plus their `+4` and `+8` right after (what the setter would compute).
- `+0` is never written. So the player's own settings, their saved profile and the options screen stay as they are, and every later recompute by the game keeps the factor.
- If a course's config rewrites the table, the code notices (the value differs from what it wrote) and takes that as the game's new level.
- The effects (4), speech (3) and announcer (2) are never touched.

This all comes from reading the translated code, not from running it. See "Not tested".

**How "another app plays music" is decided.** `AudioManager.isMusicActive()` is no use here, because the game's own stream is music too. `AudioMix` uses the playback callback (`registerAudioPlaybackCallback`, Android 8+) instead:

- It counts the active players with usage MEDIA (or UNKNOWN) and leaves out the game's own.
- Android anonymises other apps' players. The game's own player is recognised by its uid in the player description when Android shows one.
- Otherwise the one SDL stream is assumed to be the game's while it's in front.

### 3. The Tricky moment

- **Read-only state.** Player 1's rider is `[[[0x1E3C7C]+0x72C]+0xA4]`, the same path `hud_anchor.c` uses. Its Tricky letters are at `rider+0x56A8`, 0 to 6; 6 means "TRICKY". The game's own sound code compares this with 6 (`0x115870`, `0x125640`).
- **When it fires.** "It's Tricky" is a change from under 6 to 6 while riding. Riding is the race object's state (`[[[0x1E3C7C]+0x72C]+0x1C]+0x1C`, set by `RaceState_SetState` 0x2CE10): 2 StartRace, 3 Countdown, 4 Race, or 6 to 10 (the lessons). That covers races, Freeride and lift rides. 1 PreRace (intro shots), 5 EndRace, 11 the replay, and no level at all (the front-end menus) count as menus. The race boost and the menu pause use the same test, and the log shows each change once: `[mix] game state N: riding` or `not riding (menus)`. The moment ends when the letters drop, or after `OT_TRICKY_DUCK_MAX`.
- **`duck` (default).** A transient focus request, `AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK` with usage GAME. Since Android 8 the system ducks the music app itself to a low level and restores it when the focus is given back; the app doesn't have to cooperate. Meanwhile the Uber channel, which the music stream follows in the Tricky run, comes back up to the game's level, so the Tricky cue plays over your quieter music. The effects and the announcer's call play throughout. Ducking is chosen over pausing because it's smooth, it doesn't lose your place in a track, and it needs nothing from the music app. An app that marks its content as speech (podcasts) may pause instead of ducking: that is Android's rule.
- **`pause`.** For people who want the whole Tricky song. The game holds a transient audio focus request for the run (`AUDIOFOCUS_GAIN_TRANSIENT`), so Android pauses the app that plays, and gives it back afterwards. No media keys are sent: a play key goes to whichever app last had a media session, which can be an app you paused yourself.
- **Not chosen.** Duck depth and timing can't be set by an app: Android fixes the duck level (about −14 dB on current versions).

### 4. Balance

- Your music and the game's effects both play at media volume. The phone's volume keys move them together, and the balance between them is fixed by how loud each is mastered.
- Commercial music is mastered far louder than a 2001 game's effects. Defaults that turn your music down all the time would need focus all the time, which would hold your music at the duck level. That's too quiet, and it isn't adjustable.
- So the defaults are:
  - **Your music at its own level**, set with the volume keys.
  - **The game's effects, speech and announcer at the player's own Sound options levels.** These are the game's own settings in Options → Sound, saved with the profile. If the effects feel buried, raise SFX there.
  - **The game's soundtrack at 0** while your music plays (`OT_MUSIC_GAME_LEVEL=0`). Two songs at once never sound right. 0.2 to 0.3 keeps a faint bed for anyone who wants it.
  - **Your music ducked only for the Tricky moment.**
- The game's levels are not raised above 1.0. The level table allows it, but DirectSound-style volumes stop at 0 dB, and raising them would clip.
- **The race boost.** In play, another app's music can drown out the game's sound effects, and a phone has only one volume control for both, so the game balances the mix itself. The shared SDL audio backend has an output hook, `xa2_output_hook` in `xboxrecomp/src/apu/apu_xaudio2.c`. It is NULL in every build but the phone's. The phone's `mix_output()` runs on the audio thread:
  - **Loudness:** it measures the game's output (1.5 s average) and steers a gain toward −18 dBFS RMS, between 1 and `OT_MUSIC_BOOST_DB`. The gain rises over about 2 s and falls over about 0.2 s, and is held during silence so noise isn't pumped up.
  - **Limiter:** a peak limiter with a ceiling of −1 dBFS and about 150 ms release.
  - **When it runs:** only in a race, while your music plays, outside a Tricky duck or pause.
  - **Holding steady:** your music counts as playing after 1 s. While riding, it counts as stopped only after 6 s (1 s in the menus), so a track change or buffering in your music app doesn't bring the game's music up for a moment. After the game starts your music again (at the ride's start, or after a Tricky pause), the game's music stays down for 10 s while your app gets going.
- Your music app is paused in the menus and while a course loads (`OT_MUSIC_MENUS`): the game holds the audio focus there and gives it back when the ride starts, so menus get the game's own music. **Options → Extras → Music in menus: Plays on** (or `OT_MUSIC_MENUS=play`) keeps it playing there.

### 5. Bluetooth headphones

What Android reports:

- The output, through `AudioDeviceInfo` types: A2DP, LE Audio (`TYPE_BLE_HEADSET`), wired or USB.
- The latency, through `AudioTrack.getTimestamp()`. Since Android 10 the timestamps include the Bluetooth stack's reported delay.
- `AudioMix` plays a 1.2 s silent probe (usage GAME) at start and on each output change. It logs `mix: output Bluetooth, latency about N ms`, and the native side logs `[mix] output: …` in `SSX Tricky.log`.
- There is no public API that gives SDL's own stream latency, so the probe is an estimate. The game's own queue adds about 40 ms on top (`XBOX_AUDIO_QUEUE`, 8 × 256 samples).

Typical figures (published measurements, not measured here):

| Output | Typical latency |
|---|---|
| A2DP SBC / AAC | 150–250 ms |
| Samsung Galaxy Buds in game mode / Seamless codec | around 100 ms |
| LE Audio LC3 | 60–100 ms |
| Wired / USB-C | under 20 ms plus the game's queue |

Is a fixed delay offset worth adding?

- **The picture: no.** Holding the picture back by 150–250 ms to match the sound would add the same delay to every input. That's far worse in a racing game than late sound.
- **Rumble: possibly.** The phone's motor and a controller's rumble are in `ot_phone.c`, so they could be held back to land with the sound. It's not done: a crash rumble arriving 200 ms late feels wrong too.
- **The recommendation instead:**
  - use wired or USB-C earbuds, or the Buds' game mode (Galaxy Wearable → Labs → Game mode);
  - keep `XBOX_AUDIO_QUEUE` at its default;
  - read the logged latency if something feels off.

### 6. Interruptions

- **Started again by hand in a menu, then stopped:** your music is yours again, so the next ride doesn't start it.
- **Stopped by hand in the last seconds of a ride:** the menus don't pause it, so the next ride doesn't start it either.
- **A phone call during a Tricky duck:** the game still gives its focus request back when the Tricky run ends, so your music isn't left turned down after the call.
- **Leaving the game during a duck:** the focus is given back at once, and none is taken while the game is in the background.
- **Leaving or quitting the game from a menu:** the game gives the focus back, so a music app it paused may go on by itself.
- **Headphones pulled out:** Android tells music apps to pause. In a ride, the game's own music comes back about 6 s later.
- **No music app running:** nothing is paused or started.
- **Your music app doesn't go on after the game gives the focus back:** some apps don't go on by themselves after a long pause. About 5 s later the game logs `[mix] your music app did not go on by itself within 5 s: left alone`, and the game's music comes back up. The game never sends play: press play in your music app. Music you paused yourself, in any app, is never started by the game.

## Tested / not tested

Tested:

- `ot_audio_mix.c` compiles with the NDK (arm64, the phone build's flags, plus `-Wall -Wextra`) with no warnings of its own.
- `AudioMix.java` compiles with `-Xlint:all`, no warnings.
- The phone APK builds with no new warnings: the only compiler warnings are two `-Wcomment` lines from the shared `recomp_types.h`, which every file that includes it gets.
- The touch tests (`test_touch.c`, 0 failures) and the tablet checks pass with the hooks in.
- **Emulator (Android 14), the game alone, auto mode.** It starts with `[mix] music: auto`, sees no other music, and keeps the game's music up. The latency probe gave "speaker, latency about 112–113 ms". The playback list shows the game's own OpenSL ES player with its uid (`u/pid:10192/…`, `USAGE_MEDIA`). So on Android 14 the game's player is told apart exactly: "1 media player(s) playing, 1 the game's: other music off".
- **Found and fixed on the emulator.** The game's OpenSL ES player flips between started and paused many times a second on the emulator (underruns), and each flip logged a line. Now only a change in the *other* apps' music is logged.

- **Emulator, with a stand-in music app playing (USAGE_MEDIA, holding focus).**
  - **Auto mode:** it saw the other music and turned the game's music down.
  - **Pretend Tricky moment:** Android's focus log shows `ducking player piid:1047` (the music app) and then `unducking` 6 s later. That proves the duck.
  - **Game mode:** the game took focus.
  - **Found and fixed:** the music app's player flipped on and off many times a second, and the Java side logged over a thousand lines. It is now limited to one line every 2 s. The native side already waited for a steady answer, so the mix itself never flapped.
- `OT_MUSIC_MENUS` and `OT_MUSIC_BOOST_DB` (the menu pause and the race boost) compile cleanly with the NDK and the phone's flags. They are not run yet.

Not tested (each needs the game running):

- The menu pause and race start with YouTube Music, and how the race boost sounds. The log lines are `[mix] menus: your music paused`, `[mix] race: focus given back, your music app may go on` and `[mix] the game's sound raised next to your music`.
- The focus hold (menus, Tricky `pause`) on a real phone, with YouTube Music, a podcast app paused beforehand, a call in the menus, and leaving the game. Its rules have a PC test with a model of Android's focus stack (`port/tests/audio_resume_test.c`); the phone part has not run. Known limit, from the model: an app that keeps the focus while you have paused it, and goes on whenever it gets the focus back, could start when the game gives the focus back, but only while another app plays without asking for the focus.

- That channel 1 / 5 / 6 are the soundtrack, menu music and Tricky music as read from the code. Check by ear: `OT_MUSIC_MODE=mine` should silence the race and menu music and keep the effects and announcer.
- That the Tricky letters reach 6 at "It's Tricky" and drop when the run ends. Watch for `[mix] It's Tricky` in the log.
- The focus and duck behaviour with Spotify or YouTube Music on a real phone (Android 17), and whether those apps duck or pause.
- Whether Android 17 shows the game's own player's uid in the playback list (which decides between the exact count and the "one SDL stream" assumption). The log line `mix: N media player(s) playing, M the game's` shows it.
- The Bluetooth latency figures on a real phone with real headphones.

## Checking on the phone

1. Start Spotify, then the game. Your music should keep playing, and the game's menu music should fade away. In the log: `[mix] another app's music: playing`, then `[mix] the game's music down (your music)`.
2. Race and fill the Tricky meter. Your music should dip, and the game's Tricky music should play. When the run ends, your music comes back up.
3. Pause Spotify mid-race. The game's music should fade back in.
4. Set `OT_MUSIC_MODE=game` and start the game with Spotify playing. Spotify should pause.

If the game doesn't notice your music, look for `[mix] players: N media playing, M the game's (how)` in `SSX Tricky.log`. It shows what Android lists, once per change, at most every 2 s:
- `2 media playing, 1 the game's` while your music plays: noticed.
- `1 media playing, 1 the game's` while your music plays: Android has left one player out. Try `OT_MUSIC_OWN=newest`.
- `0 media playing`: Android lists neither, and the game can't tell from this list.
- `(how)` is `assumed` (the default, on most phones), `by uid` (where Android shows which app owns each player) or `by newest id` (`OT_MUSIC_OWN=newest`).
