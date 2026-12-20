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
//    duck the music app ("duck"), or the media keys pause/play ("pause");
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
import android.view.KeyEvent;

import java.util.List;

public final class AudioMix {
    private static final String TAG = "OpenTricky";
    private static AudioManager sAm;
    private static Handler sMain;
    private static volatile int sOthers;          // other apps' music players playing
    private static volatile int sOwn;             // ours among them (seen or assumed)
    private static boolean sUidShown;             // Android shows players' uids: no guessing
    private static long sLastLog;                 // count(): its last log line (uptime ms)
    private static int sFlips;                    // count(): changes not logged since
    private static volatile int sOutput;          // 0 speaker/other, 1 wired/USB, 2 Bluetooth
    private static volatile int sLatencyMs = -1;  // measured output latency, -1 = not yet
    private static volatile boolean sFront = true;
    private static volatile boolean sMeasuring;   // one probe at a time
    private static boolean sGameMode;             // OT_MUSIC_MODE=game: focus while in front
    private static AudioFocusRequest sGain, sDuck;
    private static boolean sGainHeld, sDuckHeld;
    private static final String[] OUT = { "speaker", "wired/USB", "Bluetooth" };

    private AudioMix() {}

    // ── From native: once, at the first frame. mode: 0 auto, 1 game, 2 mine ──
    public static void init(final Activity act, final int mode) {
        if (sAm != null) return;
        sAm = (AudioManager) act.getSystemService(Context.AUDIO_SERVICE);
        sMain = new Handler(Looper.getMainLooper());
        sGameMode = mode == 1;
        AudioAttributes game = new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
        sGain = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(game).setOnAudioFocusChangeListener(AudioMix::onFocus, sMain).build();
        sDuck = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
                .setAudioAttributes(game).setOnAudioFocusChangeListener(AudioMix::onFocus, sMain).build();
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
    // 2 Bluetooth); bits 8-23: measured output latency in ms + 1 (0 = unknown)
    public static int state() {
        int lat = sLatencyMs < 0 ? 0 : Math.min(0xFFFE, sLatencyMs + 1);
        return (sOthers > 0 ? 1 : 0) | (sOutput << 1) | (lat << 8);
    }

    // The Tricky moment: on = ask Android to duck the music app; off = let it back up.
    public static void duck(final int on) {
        if (sMain == null) return;
        sMain.post(() -> {
            if (on != 0 && !sDuckHeld) {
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

    // OT_TRICKY_MUSIC=pause: the media keys, as a headset's button would send
    // them, to the app that plays (its media session). 1 pause, 0 play.
    public static void mediaKey(final int pause) {
        if (sMain == null) return;
        sMain.post(() -> {
            int code = pause != 0 ? KeyEvent.KEYCODE_MEDIA_PAUSE : KeyEvent.KEYCODE_MEDIA_PLAY;
            long t = SystemClock.uptimeMillis();
            sAm.dispatchMediaKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, code, 0));
            sAm.dispatchMediaKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_UP, code, 0));
            Log.i(TAG, "mix: media key " + (pause != 0 ? "pause" : "play"));
        });
    }

    // ── Other apps' music ────────────────────────────────────────────────
    // Android lists the active players of every app, anonymised (no uid) for
    // other apps. Music apps play with USAGE_MEDIA; so does the game itself
    // (SDL's OpenSL ES stream is a STREAM_MUSIC player). Ours are told apart
    // by the uid that toString() shows where Android keeps it; where every
    // entry is anonymised, the one SDL stream is assumed to be ours while the
    // game is in front.
    private static void count(List<AudioPlaybackConfiguration> configs) {
        if (configs == null) return;
        int media = 0, own = 0;
        String me = "u/pid:" + Process.myUid() + "/";
        for (AudioPlaybackConfiguration c : configs) {
            AudioAttributes a = c.getAudioAttributes();
            int u = a != null ? a.getUsage() : AudioAttributes.USAGE_UNKNOWN;
            if (u != AudioAttributes.USAGE_MEDIA && u != AudioAttributes.USAGE_UNKNOWN) continue;
            media++;
            String d = String.valueOf(c);
            if (d.contains(me)) { own++; sUidShown = true; }
        }
        // anonymised (no uid ever shown): SDL's stream is assumed to be one
        // of them. Where uids show, never: the game's own player stops for a
        // moment on an underrun, and the other app's would be taken for it.
        if (!sUidShown && own == 0 && sFront && media > 0) own = 1;
        int others = Math.max(0, media - own);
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
    private static void onFocus(int change) {
        if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
            sGainHeld = false;
            sDuckHeld = false;
            Log.i(TAG, "mix: audio focus lost (" + change + ")");
        }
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
        if ((out != sOutput || sLatencyMs < 0) && !sMeasuring) {
            sOutput = out;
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
            }
        }, "ot-latency").start();
    }
}
