// SPDX-License-Identifier: GPL-3.0-only
// OpenTricky for Android TV (a Chromecast with Google TV and the like):
// the phone build's activity and native code, with what a TV needs on top.
// Built only by port/android/tv/build_tv.sh. Design: docs/android-tv/.
//
//   OT_FORM=tv, OT_TOUCH=off   no touch overlay (a TV has no touchscreen);
//                              a line in "SSX Tricky env.txt" still wins
//   the remote                 its D-pad, OK and Back reach the game as the
//                              keyboard keys the game already knows
//                              (controls.c defaults): arrows = D-pad,
//                              OK = Space = Cross/A, Back = Escape = Circle/B,
//                              OK held 0.6 s, or Play/Pause = Enter = Start
//   no remote as player 1      SDL would take the remote (a D-pad device) for
//                              a game controller and give it player 1's slot,
//                              ahead of the Bluetooth pad. Its VID/PID go in
//                              SDL_GAMECONTROLLER_IGNORE_DEVICES before SDL
//                              starts, so the pad is player 1.
// A controller's own buttons go to SDL untouched (Xbox or DualSense over
// Bluetooth, as on the phone).
package com.opentricky.tv;

import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.system.Os;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;

import com.opentricky.phone.PhoneActivity;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.LinkedHashSet;
import java.util.Set;

public class TvActivity extends PhoneActivity {
    private static final String TAG = "OpenTricky";
    private static final long START_HOLD_MS = 600;

    private final Handler mMain = new Handler(Looper.getMainLooper());
    private boolean mOkDown;
    private final Runnable mOkLong = new Runnable() {
        @Override
        public void run() {
            // OK held: Start (the title's "press Start", pausing a race)
            if (!mOkDown) return;
            tap(KeyEvent.KEYCODE_ENTER);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        setenv("OT_FORM", "tv");        // before DeviceSetup, which sets it too
        setenv("OT_TOUCH", "off");
        setenv("XBOX_XMAS_HATS", "0");  // extra drawing, not yet measured on a TV; a line in env.txt wins
        ignoreRemotes();
        discOnUsbDrive();
        super.onCreate(savedInstanceState);
    }

    private static void setenv(String k, String v) {
        try {
            Os.setenv(k, v, false);
        } catch (Exception e) {
            Log.w(TAG, "setenv " + k + ": " + e);
        }
    }

    private static boolean isPad(int sources) {
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    // Remotes and keyboards SDL would count as joysticks: never controllers.
    // The TV has little storage: with no "game" folder on it, the disc image
    // (.iso) can sit on a USB drive (a USB-C hub with power passthrough), in
    // this app's own folder there -- Android/data/com.opentricky.tv/files --
    // which needs no permission. Found here; the game reads OT_DISC_IMAGE.
    private void discOnUsbDrive() {
        File[] dirs = getExternalFilesDirs(null);
        if (dirs == null || dirs.length < 2 || dirs[0] == null) return;
        // Both files, as the game asks: a half-copied folder gives way to the disc image.
        if (new File(dirs[0], "game/default.xbe").isFile()
            && new File(dirs[0], "game/data/fonts/title.ffn").isFile()) return;
        for (int i = 1; i < dirs.length; i++) {
            File[] isos = dirs[i] == null ? null
                : dirs[i].listFiles((d, n) -> n.toLowerCase().endsWith(".iso") || n.toLowerCase().endsWith(".xiso"));
            if (isos != null && isos.length > 0) {
                Log.i(TAG, "disc image on a USB drive: " + isos[0]);
                setenv("OT_DISC_IMAGE", isos[0].getAbsolutePath());
                return;
            }
        }
    }

    private static void ignoreRemotes() {
        Set<String> ids = new LinkedHashSet<>();
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if (isPad(s) || (s & InputDevice.SOURCE_DPAD) != InputDevice.SOURCE_DPAD) continue;
            ids.add(String.format("0x%04x/0x%04x", d.getVendorId(), d.getProductId()));
            Log.i(TAG, "tv: remote \"" + d.getName() + "\" is not a controller ("
                    + String.format("%04x:%04x", d.getVendorId(), d.getProductId()) + ")");
        }
        if (!ids.isEmpty()) setenv("SDL_GAMECONTROLLER_IGNORE_DEVICES", String.join(",", ids));
    }

    // The game reads the keyboard once a frame: a press shorter than a
    // frame or two (a quick tap, adb's "input keyevent") would be missed, so
    // each key stays down at least MIN_HOLD_MS.
    private static final long MIN_HOLD_MS = 80;
    private final android.util.SparseLongArray mDownAt = new android.util.SparseLongArray();
    private final android.util.SparseArray<Runnable> mPendingUp = new android.util.SparseArray<>();

    private void keyDown(int keycode) {
        Runnable r = mPendingUp.get(keycode);
        if (r != null) { mMain.removeCallbacks(r); mPendingUp.remove(keycode); }
        mDownAt.put(keycode, android.os.SystemClock.uptimeMillis());
        SDLActivity.onNativeKeyDown(keycode);
    }

    private void keyUp(final int keycode) {
        long held = android.os.SystemClock.uptimeMillis() - mDownAt.get(keycode, 0);
        if (held >= MIN_HOLD_MS) { SDLActivity.onNativeKeyUp(keycode); return; }
        Runnable r = new Runnable() {
            @Override
            public void run() {
                mPendingUp.remove(keycode);
                SDLActivity.onNativeKeyUp(keycode);
            }
        };
        mPendingUp.put(keycode, r);
        mMain.postDelayed(r, MIN_HOLD_MS - held);
    }

    private void tap(int keycode) {
        keyDown(keycode);
        keyUp(keycode);
    }

    // What a remote key becomes (a keycode SDL turns into the game's key), or 0.
    private static int remoteKey(int k) {
        switch (k) {
        case KeyEvent.KEYCODE_DPAD_UP:
        case KeyEvent.KEYCODE_DPAD_DOWN:
        case KeyEvent.KEYCODE_DPAD_LEFT:
        case KeyEvent.KEYCODE_DPAD_RIGHT:   return k;                            // arrows: D-pad
        case KeyEvent.KEYCODE_BACK:
        case KeyEvent.KEYCODE_ESCAPE:       return KeyEvent.KEYCODE_ESCAPE;      // Circle / B
        case KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE:
        case KeyEvent.KEYCODE_MEDIA_PLAY:
        case KeyEvent.KEYCODE_MEDIA_PAUSE:
        case KeyEvent.KEYCODE_MENU:         return KeyEvent.KEYCODE_ENTER;       // Start
        default:                            return 0;
        }
    }

    private static boolean isOk(int k) {
        return k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER
            || k == KeyEvent.KEYCODE_NUMPAD_ENTER || k == KeyEvent.KEYCODE_BUTTON_SELECT;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent ev) {
        InputDevice d = ev.getDevice();
        int src = d != null ? d.getSources() : ev.getSource();
        if (isPad(src)) return super.dispatchKeyEvent(ev);     // a controller: SDL's
        int k = ev.getKeyCode(), a = ev.getAction();
        if (a != KeyEvent.ACTION_DOWN && a != KeyEvent.ACTION_UP) return super.dispatchKeyEvent(ev);
        boolean down = a == KeyEvent.ACTION_DOWN;
        if (isOk(k)) {
            // OK: Cross while held; held 0.6 s: Start as well (the title,
            // pausing a race without a controller)
            if (down && ev.getRepeatCount() == 0) {
                mOkDown = true;
                keyDown(KeyEvent.KEYCODE_SPACE);
                mMain.postDelayed(mOkLong, START_HOLD_MS);
            } else if (!down) {
                mOkDown = false;
                mMain.removeCallbacks(mOkLong);
                keyUp(KeyEvent.KEYCODE_SPACE);
            }
            return true;
        }
        int m = remoteKey(k);
        if (m == 0) return super.dispatchKeyEvent(ev);         // Home, volume, ...: Android's
        if (down) {
            if (ev.getRepeatCount() == 0) keyDown(m);
        } else {
            keyUp(m);
        }
        return true;
    }
}
