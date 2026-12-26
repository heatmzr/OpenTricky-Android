// SPDX-License-Identifier: MIT
// Copyright (c) 2026 heatmzr
// OpenTricky for Android phones: the game's sound next to a music app
// (Spotify, YouTube Music, ...). Design: docs/android/MUSIC-MIXING.md.
// Native side: port/src/android/ot_audio_mix.c, which calls the static
// methods below from the game's thread.
//
// What it does here, on Android's side:
//  - tells the game whether another app is playing music (a playback
//    callback: active players with USAGE_MEDIA, ours left out);
//  - "game" mode only: takes audio focus while the game is in front, so a
//    music app pauses (the game's own music then plays alone);
//  - the Tricky moment: a short transient focus request that lets Android
//    duck the music app ("duck");
//  - menus, and the Tricky moment with "pause": a held transient focus
//    request. Android pauses the app that plays and, when it is given back,
//    tells only that app it may go on. No media keys: a play key goes to
//    whichever app last had a media session, which may be one the player
//    paused themselves;
//  - the output: speaker, wired or Bluetooth, and the latency Android
//    reports for it (logged; see the doc's Bluetooth section).
// The game's stream itself is SDL's (OpenSL ES, usage MEDIA): never touched.
package com.opentricky.phone;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioPlaybackConfiguration;
import android.media.AudioTimestamp;
import android.media.AudioTrack;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;

import java.util.List;

public final class AudioMix {
    private static final String TAG = "OpenTricky";
    private static AudioManager sAm;
    private static Handler sMain;
    private static volatile int sOthers;          // other apps' music players playing
    private static volatile int sOwn;             // ours among them (seen or assumed)
    private static boolean sUidShown;             // Android shows players' uids: no guessing
    private static volatile int sMedia;           // media players in Android's list (ours included)
    private static volatile int sHow;             // how ours was found: 0 assumed, 1 uid, 2 newest id
    private static boolean sNewest;               // OT_MUSIC_OWN=newest: ours by its player id
    private static int sOwnPiid = -1;             // that id, -1 = not known yet
    private static long sLastLog;                 // count(): its last log line (uptime ms)
    private static int sFlips;                    // count(): changes not logged since
    private static volatile int sOutput;          // 0 speaker/other, 1 wired/USB, 2 Bluetooth
    private static volatile int sLatencyMs = -1;  // measured output latency, -1 = not yet
    private static volatile boolean sFront = true;
    private static volatile boolean sMeasuring;   // one probe at a time
    private static boolean sGameMode;             // OT_MUSIC_MODE=game: focus while in front
    private static AudioFocusRequest sGain, sDuck;
    private static boolean sGainHeld, sDuckHeld;
    private static AudioFocusRequest sHold;       // menus / Tricky pause: GAIN_TRANSIENT
    private static boolean sHoldHeld;
    private static final String[] OUT = { "speaker", "wired/USB", "Bluetooth" };

    private AudioMix() {}

    // ── From native: once, at the first frame. mode: 0 auto, 1 game, 2 mine;
    // bit 0x10: OT_MUSIC_OWN=newest ──
    public static void init(final Activity act, final int mode) {
        if (sAm != null) return;
        sAm = (AudioManager) act.getSystemService(Context.AUDIO_SERVICE);
        sMain = new Handler(Looper.getMainLooper());
        sGameMode = (mode & 0xF) == 1;
        sNewest = (mode & 0x10) != 0;
        AudioAttributes game = new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
        sGain = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(game).setOnAudioFocusChangeListener(AudioMix::onFocus, sMain).build();
        sDuck = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
                .setAudioAttributes(game).setOnAudioFocusChangeListener(AudioMix::onFocus, sMain).build();
        // its own listener object: Android tells focus requests apart by their
        // listener, so the hold never replaces or ends the duck or "game" request
        sHold = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
                .setAudioAttributes(game).setWillPauseWhenDucked(false)
                .setOnAudioFocusChangeListener(new AudioManager.OnAudioFocusChangeListener() {
                    @Override public void onAudioFocusChange(int change) {
                        // music started by hand takes the focus for good: not held any more
                        if (change == AudioManager.AUDIOFOCUS_LOSS) sHoldHeld = false;
                        if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
                            Log.i(TAG, "mix: held focus lost (" + change + ")");
                    }
                }, sMain).build();
        sMain.post(() -> {
            sAm.registerAudioPlaybackCallback(new AudioManager.AudioPlaybackCallback() {
                @Override
                public void onPlaybackConfigChanged(List<AudioPlaybackConfiguration> configs) {
                    count(configs);
                }
            }, sMain);
            count(sAm.getActivePlaybackConfigurations());
            sAm.registerAudioDeviceCallback(new AudioDeviceCallback() {
                @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { route(); }
                @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { route(); }
            }, sMain);
            act.getApplication().registerActivityLifecycleCallbacks(new Lifecycle());
            // (the device callback calls route() at once with every device)
            if (sGameMode) gain(true);
        });
    }

    // bit 0: another app plays music; bits 1-2: output (0 speaker, 1 wired,
    // 2 Bluetooth); bits 4-7: media players listed (up to 15); bits 8-23:
    // measured output latency in ms + 1 (0 = unknown); bits 24-27: how many of
    // them are the game's; bits 28-29: how ours was found (0 assumed, 1 uid,
    // 2 newest id). The native side logs the counts in the game's own log.
    public static int state() {
        int lat = sLatencyMs < 0 ? 0 : Math.min(0xFFFE, sLatencyMs + 1);
        return (sOthers > 0 ? 1 : 0) | (sOutput << 1) | (Math.min(15, sMedia) << 4) | (lat << 8)
                | (Math.min(15, sOwn) << 24) | ((sHow & 3) << 28);
    }

    // The Tricky moment: on = ask Android to duck the music app; off = let it back up.
    public static void duck(final int on) {
        if (sMain == null) return;
        sMain.post(() -> {
            // (not once the game has left the front: its thread stops there,
            // so nothing would give the focus back)
            if (on != 0 && !sDuckHeld && sFront) {
                int r = sAm.requestAudioFocus(sDuck);
                sDuckHeld = r == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
                Log.i(TAG, "mix: Tricky -- music app ducked (" + (sDuckHeld ? "granted" : "refused " + r) + ")");
            } else if (on == 0 && sDuckHeld) {
                sAm.abandonAudioFocusRequest(sDuck);
                sDuckHeld = false;
                Log.i(TAG, "mix: Tricky over -- music app back up");
            }
        });
    }

    // Menus, and OT_TRICKY_MUSIC=pause: 1 = hold a transient focus request, so
    // Android pauses the app that holds the focus (the one playing); 0 = give
    // it back, and Android tells only that app it may go on. An app the
    // player paused themselves, or one that lost the focus for good earlier,
    // is not told anything. Giving back a request not held does nothing.
    public static void hold(final int on) {
        if (sMain == null) return;
        sMain.post(() -> {
            if (on != 0 && !sHoldHeld && sFront) {
                int r = sAm.requestAudioFocus(sHold);
                sHoldHeld = r == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
                Log.i(TAG, "mix: focus held, the music app pauses (" + (sHoldHeld ? "granted" : "refused " + r) + ")");
            } else if (on == 0 && sHoldHeld) {
                sAm.abandonAudioFocusRequest(sHold);
                sHoldHeld = false;
                Log.i(TAG, "mix: focus given back, the music app may go on");
            }
        });
    }

    // ── Other apps' music ────────────────────────────────────────────────
    // Android lists the active players of every app, anonymised (no uid) for
    // other apps. Music apps play with USAGE_MEDIA; so does the game itself
    // (SDL's OpenSL ES stream is a STREAM_MUSIC player). Ours are told apart
    // by the uid that toString() shows where Android keeps it. A normal app
    // gets every entry anonymised, its own too (uid -1, AOSP
    // PlaybackActivityMonitor.anonymizeForPublicConsumption), and players
    // Android counts as inactive are left out of the list. There, by default,
    // the one SDL stream is assumed to be ours while the game is in front;
    // with OT_MUSIC_OWN=newest, ours is the newest player id seen at the start
    // (see judge()).
    private static void count(List<AudioPlaybackConfiguration> configs) {
        if (configs == null) return;
        int media = 0, byUid = 0;
        int[] piids = new int[configs.size()];
        String me = "u/pid:" + Process.myUid() + "/";
        for (AudioPlaybackConfiguration c : configs) {
            AudioAttributes a = c.getAudioAttributes();
            int u = a != null ? a.getUsage() : AudioAttributes.USAGE_UNKNOWN;
            if (u != AudioAttributes.USAGE_MEDIA && u != AudioAttributes.USAGE_UNKNOWN) continue;
            String d = String.valueOf(c);
            piids[media++] = piidOf(d);
            if (d.contains(me)) { byUid++; sUidShown = true; }
        }
        int[] r = judge(java.util.Arrays.copyOf(piids, media), byUid, sUidShown, sFront, sNewest, sOwnPiid);
        int others = r[0], own = r[1];
        if (r[2] != sOwnPiid && r[2] >= 0)
            Log.i(TAG, "mix: the game's player taken as id " + r[2] + " (of " + media + " media)");
        sOwnPiid = r[2];
        sHow = sUidShown ? 1 : sNewest ? 2 : 0;
        sMedia = media;
        // (the game's own player starts and stops many times a second on an
        // underrun: only a change of the others is worth a line)
        // A music app's player can also flip on and off many times a second
        // (the native side waits for a steady answer): at most a line every 2 s.
        if (others != sOthers) {
            long now = SystemClock.uptimeMillis();
            if (now - sLastLog >= 2000) {
                Log.i(TAG, "mix: " + media + " media player(s) playing, " + own + " the game's: other music "
                        + (others > 0 ? "on" : "off") + (sFlips > 0 ? " (" + sFlips + " changes since the last line)" : ""));
                sLastLog = now;
                sFlips = 0;
            } else {
                sFlips++;
            }
        }
        sOwn = own;
        sOthers = others;
    }

    // "AudioPlaybackConfiguration piid:123 deviceIds:..." -> 123, or -1. The
    // id survives Android's anonymising; its getter is a system API, the text
    // is public.
    static int piidOf(String d) {
        int i = d.indexOf("piid:"), v = 0, n = 0;
        if (i < 0) return -1;
        for (i += 5; i < d.length() && Character.isDigit(d.charAt(i)); i++, n++) v = v * 10 + (d.charAt(i) - '0');
        return n > 0 ? v : -1;
    }

    // The rule, kept apart so a host test can check it (port/tests/AudioMixJudgeTest.java).
    // piids: the media players listed now; byUid: ours among them by uid.
    // Returns { others, ours, our player id (or -1) }.
    //  - uids shown: ours by uid.
    //  - default, uids hidden: one of them is assumed ours while in front.
    //  - newest: ours is the newest id seen while in front with no id known
    //    (the game's stream starts after a music app that already plays). If
    //    that id leaves the list and a newer one appears, the stream was made
    //    again (a device change): the newer is ours. While ours is not listed
    //    (an underrun), every listed player is someone else's.
    static int[] judge(int[] piids, int byUid, boolean uidShown, boolean front, boolean newest, int ownPiid) {
        int n = piids.length, own, max = -1;
        boolean listed = false;
        for (int p : piids) { if (p > max) max = p; if (p == ownPiid && p >= 0) listed = true; }
        if (uidShown) {
            own = byUid;
        } else if (newest) {
            if (front && n > 0 && (ownPiid < 0 || (!listed && max > ownPiid))) { ownPiid = max; listed = max >= 0; }
            own = listed ? 1 : 0;
        } else {
            own = front && n > 0 ? 1 : 0;
        }
        return new int[] { Math.max(0, n - own), own, ownPiid };
    }

    // ── Focus ────────────────────────────────────────────────────────────
    private static void gain(boolean on) {
        if (on && !sGainHeld) {
            sGainHeld = sAm.requestAudioFocus(sGain) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            Log.i(TAG, "mix: game music mode -- audio focus " + (sGainHeld ? "taken (a music app pauses)" : "refused"));
        } else if (!on && sGainHeld) {
            sAm.abandonAudioFocusRequest(sGain);
            sGainHeld = false;
        }
    }

    // Another app took focus (a call, or music started by hand): the game's
    // sound keeps playing as SDL plays it -- nothing here pauses it -- and
    // the focus is not asked for again until the game comes back to front.
    // A transient loss (a call) leaves our request waiting in Android's list,
    // and Android hands the focus back afterwards. So it still counts as held,
    // and is given up as usual; otherwise the music app would stay ducked.
    private static void onFocus(int change) {
        if (change == AudioManager.AUDIOFOCUS_LOSS) {
            sGainHeld = false;
            sDuckHeld = false;
        }
        if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
            Log.i(TAG, "mix: audio focus lost (" + change + ")");
    }

    private static final class Lifecycle implements Application.ActivityLifecycleCallbacks {
        @Override public void onActivityResumed(Activity a) {
            sFront = true;
            if (sGameMode) gain(true);
            route();
        }
        @Override public void onActivityPaused(Activity a) {
            sFront = false;
            if (sDuckHeld) { sAm.abandonAudioFocusRequest(sDuck); sDuckHeld = false; }
            // leaving the game gives the held focus back too: the music app the
            // game paused may go on (the game's thread stops in the background)
            if (sHoldHeld) { sAm.abandonAudioFocusRequest(sHold); sHoldHeld = false; }
            gain(false);
        }
        @Override public void onActivityCreated(Activity a, Bundle b) {}
        @Override public void onActivityStarted(Activity a) {}
        @Override public void onActivityStopped(Activity a) {}
        @Override public void onActivitySaveInstanceState(Activity a, Bundle b) {}
        @Override public void onActivityDestroyed(Activity a) {}
    }

    // ── The output and its latency ───────────────────────────────────────
    // Which output media goes to: Android sends media to the newest of
    // Bluetooth, wired, speaker; a connected A2DP or LE Audio sink wins.
    private static void route() {
        int out = 0;
        for (AudioDeviceInfo d : sAm.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
            int t = d.getType();
            if (t == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP || t == AudioDeviceInfo.TYPE_BLE_HEADSET
                    || t == AudioDeviceInfo.TYPE_BLE_SPEAKER) { out = 2; break; }
            if (t == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || t == AudioDeviceInfo.TYPE_WIRED_HEADSET
                    || t == AudioDeviceInfo.TYPE_USB_HEADSET) out = 1;
        }
        boolean changed = out != sOutput;
        sOutput = out;                  // at once, also while a probe runs
        if ((changed || sLatencyMs < 0) && !sMeasuring) {
            sMeasuring = true;
            measure(out);
        }
    }

    // A short silent stream of our own (USAGE_GAME, not counted as music):
    // what Android's timestamps say lies between a written frame and the
    // ear. Since Android 10 the timestamps include a Bluetooth headset's
    // delay as the stack reports it. Logged, and kept for the native side.
    private static void measure(final int out) {
        new Thread(() -> {
            int rate = 48000;
            AudioTrack t = null;
            try {
                t = new AudioTrack.Builder()
                        .setAudioAttributes(new AudioAttributes.Builder()
                                .setUsage(AudioAttributes.USAGE_GAME)
                                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build())
                        .setAudioFormat(new AudioFormat.Builder().setSampleRate(rate)
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
                        .setTransferMode(AudioTrack.MODE_STREAM).build();
                short[] silence = new short[rate / 50 * 2];          // 20 ms
                long written = 0;
                t.play();
                AudioTimestamp ts = new AudioTimestamp();
                long end = SystemClock.elapsedRealtime() + 1200, best = -1;
                while (SystemClock.elapsedRealtime() < end) {
                    t.write(silence, 0, silence.length);
                    written += silence.length / 2;
                    if (written > rate / 2 && t.getTimestamp(ts)) {
                        // frames still to be heard, plus the time since the stamp
                        long ageNs = System.nanoTime() - ts.nanoTime;
                        long ms = (written - ts.framePosition) * 1000L / rate - ageNs / 1000000L;
                        if (ms > 0) best = best < 0 ? ms : Math.min(best, ms);
                    }
                }
                sLatencyMs = (int) Math.max(0, best);
                Log.i(TAG, "mix: output " + OUT[out] + ", latency about " + best + " ms (Android's timestamps)");
            } catch (Exception e) {
                Log.w(TAG, "mix: latency probe: " + e);
            } finally {
                if (t != null) t.release();
                sMeasuring = false;
                if (sOutput != out) {   // plugged in or pulled out meanwhile: measure that one
                    sLatencyMs = -1;
                    sMain.post(AudioMix::route);
                }
            }
        }, "ot-latency").start();
    }
}
