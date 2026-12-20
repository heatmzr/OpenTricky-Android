// SPDX-License-Identifier: GPL-3.0-only
// OpenTricky for Android phones: SDL's activity, loading the game's library
// (libmain.so), plus what the touch controls and controllers need from Java:
// haptics, the phone's and the controllers' rumble, the safe area (camera
// hole, gesture bar), the display rate and the edge swipes.
// Native side: port/src/android/ot_phone.c. Design: docs/android/TOUCH-CONTROLS.md.
package com.opentricky.phone;

import android.content.Context;
import android.graphics.Rect;
import android.net.wifi.WifiManager;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.Bundle;
import android.os.CombinedVibration;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.util.Log;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.InputDevice;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.List;

import org.libsdl.app.SDLActivity;

public class PhoneActivity extends SDLActivity {
    private static final String TAG = "OpenTricky";
    private static volatile int[] sInsets = new int[4];   // left, top, right, bottom (px)
    private static Vibrator sVib;
    private static boolean sAmp;

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // phone or tablet, the tablet's first-run files, the HD pack: before
        // super.onCreate, where SDL loads the game's library (DeviceSetup.java)
        DeviceSetup.apply(this);
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = (VibratorManager) getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            sVib = vm != null ? vm.getDefaultVibrator() : null;
        } else {
            sVib = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        }
        if (sVib != null && !sVib.hasVibrator()) sVib = null;
        sAmp = sVib != null && sVib.hasAmplitudeControl();
        displayRate();
        netLock(true);
        final View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets in) {
                readInsets(in);
                return v.onApplyWindowInsets(in);
            }
        });
        decor.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
            @Override
            public void onLayoutChange(View v, int l, int t, int r, int b, int ol, int ot, int or, int ob) {
                excludeEdges(v, r - l, b - t);
            }
        });
    }

    // ── In-room multiplayer: Android drops Wi-Fi broadcasts to save power
    // unless an app holds a multicast lock. Held only while XBOX_NET is set
    // (host or join), released when the app closes. ──
    private WifiManager.MulticastLock mNetLock;

    private void netLock(boolean on) {
        try {
            if (on && mNetLock == null && !env("XBOX_NET", "").isEmpty()) {
                WifiManager wm = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
                if (wm == null) return;
                mNetLock = wm.createMulticastLock("OpenTricky netplay");
                mNetLock.setReferenceCounted(false);
                mNetLock.acquire();
                Log.i("OpenTricky", "netplay: Wi-Fi multicast lock held");
            } else if (!on && mNetLock != null) {
                mNetLock.release();
                mNetLock = null;
            }
        } catch (Exception e) {
            Log.w("OpenTricky", "netplay: no multicast lock: " + e);
        }
    }

    @Override
    protected void onDestroy() {
        netLock(false);
        super.onDestroy();
    }

    // ── Settings from "SSX Tricky env.txt" (the game copies it there) ──
    private String env(String key, String def) {
        File dir = getExternalFilesDir(null);
        if (dir == null) return def;
        File f = new File(dir, "SSX Tricky env.txt");
        try (BufferedReader r = new BufferedReader(new FileReader(f))) {
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith("#") || !line.startsWith(key + "=")) continue;
                return line.substring(key.length() + 1).trim();
            }
        } catch (Exception e) {
            // first run: the file is not there yet
        }
        return def;
    }

    // The game makes 60 pictures a second. 60 (default): the screen runs at
    // 60 Hz too -- every picture shown once, steady, and the S26's panel uses
    // less power. 120: the screen at 120 Hz (each picture twice).
    private void displayRate() {
        String want = env("OT_PHONE_REFRESH", "60");
        float hz = "120".equals(want) ? 120f : 60f;
        try {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            Display d = Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay();
            if (d != null) {
                Display.Mode cur = d.getMode(), best = null;
                for (Display.Mode m : d.getSupportedModes()) {
                    if (m.getPhysicalWidth() != cur.getPhysicalWidth() || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
                    if (best == null || Math.abs(m.getRefreshRate() - hz) < Math.abs(best.getRefreshRate() - hz)) best = m;
                }
                if (best != null) lp.preferredDisplayModeId = best.getModeId();
            }
            lp.preferredRefreshRate = hz;
            getWindow().setAttributes(lp);
            Log.i(TAG, "display rate: asked for " + hz + " Hz");
        } catch (Exception e) {
            Log.w(TAG, "display rate: " + e);
        }
    }

    // ── The safe area: the camera hole and the gesture bar ───────────
    private void readInsets(WindowInsets in) {
        int l = 0, t = 0, r = 0, b = 0;
        if (Build.VERSION.SDK_INT >= 28) {
            DisplayCutout c = in.getDisplayCutout();
            if (c != null) { l = c.getSafeInsetLeft(); t = c.getSafeInsetTop(); r = c.getSafeInsetRight(); b = c.getSafeInsetBottom(); }
        }
        if (Build.VERSION.SDK_INT >= 29) {
            android.graphics.Insets g = in.getMandatorySystemGestureInsets();
            b = Math.max(b, g.bottom);
        }
        sInsets = new int[] { l, t, r, b };
    }

    // Swipes from the screen's sides over the controls steer, not "back"
    // (Android allows 200 dp per side; in immersive mode the system bars
    // need a swipe in from the edge anyway).
    private void excludeEdges(View v, int w, int h) {
        if (Build.VERSION.SDK_INT < 29 || w <= 0 || h <= 0) return;
        int dp200 = (int) (200 * getResources().getDisplayMetrics().density);
        int band = (int) (40 * getResources().getDisplayMetrics().density);
        List<Rect> rects = new ArrayList<>();
        int top = Math.max(0, h - dp200);
        rects.add(new Rect(0, top, band, h));
        rects.add(new Rect(w - band, top, w, h));
        v.setSystemGestureExclusionRects(rects);
    }

    // ── Called from native code (ot_phone.c) ──────────────────────────
    public static int[] safeInsets() {
        return sInsets.clone();
    }

    // 0 tick (a button), 1 click (a jump), 2 heavy (a cancel), 3 rise
    public static void haptic(int kind) {
        Vibrator v = sVib;
        if (v == null) return;
        try {
            VibrationEffect e;
            if (kind == 3 && Build.VERSION.SDK_INT >= 31 &&
                    v.areAllPrimitivesSupported(VibrationEffect.Composition.PRIMITIVE_QUICK_RISE)) {
                e = VibrationEffect.startComposition()
                        .addPrimitive(VibrationEffect.Composition.PRIMITIVE_QUICK_RISE, 0.6f).compose();
            } else {
                int id = kind == 0 ? VibrationEffect.EFFECT_TICK
                       : kind == 1 ? VibrationEffect.EFFECT_CLICK : VibrationEffect.EFFECT_HEAVY_CLICK;
                e = VibrationEffect.createPredefined(id);
            }
            if (Build.VERSION.SDK_INT >= 33) {
                v.vibrate(e, VibrationAttributes.createForUsage(VibrationAttributes.USAGE_TOUCH));
            } else {
                v.vibrate(e);
            }
        } catch (Exception ex) {
            Log.w(TAG, "haptic: " + ex);
        }
    }

    private static final AudioAttributes GAME = new AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME).build();

    // The game's rumble on the phone while you play by touch: 0..255.
    public static void phoneRumble(int amp) {
        Vibrator v = sVib;
        if (v == null) return;
        try {
            if (amp <= 0) { v.cancel(); return; }
            v.vibrate(VibrationEffect.createOneShot(3000, sAmp ? Math.min(255, amp) : VibrationEffect.DEFAULT_AMPLITUDE), GAME);
        } catch (Exception ex) {
            Log.w(TAG, "rumble: " + ex);
        }
    }

    // A controller's rumble through Android (a DualSense over Bluetooth):
    // low = the big motor, high = the small one, 0..255.
    public static void padRumble(int low, int high) {
        try {
            for (int id : InputDevice.getDeviceIds()) {
                InputDevice dev = InputDevice.getDevice(id);
                if (dev == null || (dev.getSources() & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD) continue;
                vibrate(dev, low, high);
            }
        } catch (Exception ex) {
            Log.w(TAG, "controller rumble: " + ex);
        }
    }

    // One controller's rumble (with two pads, each player's
    // rumble stays on their own pad). The pad is the nth one with this USB
    // vendor and product id in SDL's own Java list, which SDL keeps in the
    // same order as its native list (ot_phone.c pad_key). nth < 0, or a pad
    // not found: every pad, as before.
    public static void padRumbleOne(int vendor, int product, int nth, int low, int high) {
        InputDevice dev = nth < 0 ? null : sdlPad(vendor, product, nth);
        if (dev == null) { padRumble(low, high); return; }
        try {
            vibrate(dev, low, high);
        } catch (Exception ex) {
            Log.w(TAG, "controller rumble: " + ex);
        }
    }

    // SDL's list of joysticks (org.libsdl.app.SDLControllerManager's
    // handler, field mJoysticks: SDLJoystick objects with device_id), read
    // by reflection; null when this SDL has none of it.
    private static InputDevice sdlPad(int vendor, int product, int nth) {
        try {
            Class<?> mgr = Class.forName("org.libsdl.app.SDLControllerManager");
            java.lang.reflect.Field hf = mgr.getDeclaredField("mJoystickHandler");
            hf.setAccessible(true);
            Object handler = hf.get(null);
            java.lang.reflect.Field lf = null;
            for (Class<?> k = handler == null ? null : handler.getClass(); k != null && lf == null; k = k.getSuperclass()) {
                try { lf = k.getDeclaredField("mJoysticks"); } catch (NoSuchFieldException e) { /* the parent's */ }
            }
            if (lf == null) return null;
            lf.setAccessible(true);
            List<?> list = (List<?>) lf.get(handler);
            int n = 0;
            for (Object j : list.toArray()) {
                java.lang.reflect.Field idf = j.getClass().getDeclaredField("device_id");
                idf.setAccessible(true);
                InputDevice dev = InputDevice.getDevice(idf.getInt(j));
                if (dev == null || dev.getVendorId() != vendor || dev.getProductId() != product) continue;
                if (n++ == nth) return dev;
            }
        } catch (Exception ex) {
            Log.w(TAG, "controller rumble: SDL's pad list: " + ex);
        }
        return null;
    }

    private static void vibrate(InputDevice dev, int low, int high) {
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = dev.getVibratorManager();
            int[] ids = vm.getVibratorIds();
            if (ids.length == 0) return;
            if (low <= 0 && high <= 0) { vm.cancel(); return; }
            if (ids.length >= 2) {
                CombinedVibration.ParallelCombination p = CombinedVibration.startParallel();
                if (low > 0) p.addVibrator(ids[0], VibrationEffect.createOneShot(5000, Math.min(255, low)));
                if (high > 0) p.addVibrator(ids[1], VibrationEffect.createOneShot(5000, Math.min(255, high)));
                vm.vibrate(p.combine());
            } else {
                vm.vibrate(CombinedVibration.createParallel(
                        VibrationEffect.createOneShot(5000, Math.min(255, Math.max(low, high)))));
            }
        } else {
            Vibrator v = dev.getVibrator();
            if (v == null || !v.hasVibrator()) return;
            if (low <= 0 && high <= 0) v.cancel();
            else v.vibrate(VibrationEffect.createOneShot(5000, v.hasAmplitudeControl()
                    ? Math.min(255, Math.max(low, high)) : VibrationEffect.DEFAULT_AMPLITUDE));
        }
    }
}
