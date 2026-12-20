// SPDX-License-Identifier: GPL-3.0-only
// OpenTricky for Android: what differs between a phone and a tablet, and the
// HD pack's defaults. Called from PhoneActivity.onCreate before SDL loads the
// game's library, so the game reads what is set here (Os.setenv: the
// process's own environment, the one native getenv() reads).
//
//   OT_FORM             "tablet" when Android's smallest screen width is 600 dp
//                       or more (a Galaxy Tab S6: 800 dp), else "phone". The
//                       touch layouts' defaults follow it (ot_tablet.c).
//   first run           on a tablet, assets/tablet/ "SSX Tricky env.txt" and
//                       settings.ini go to the files folder before the game
//                       copies the phone's (which it only does when missing).
//   XBOX_HD_TEXTURES_MB the memory for an HD pack, from the device's RAM,
//                       when an "hd" folder beside env.txt holds files
//   XBOX_HD_TEXTURES_MAXDIM 512 under 9 GB of RAM (each texture at most 512)
//   XBOX_HD_TEXTURES    that folder, only with OT_HD_AUTO=1 in env.txt (off by
//                       default until it has been tried on a real tablet and
//                       phone; XBOX_HD_TEXTURES=<folder> in env.txt also works)
//
// None overwrites what is already set, and "SSX Tricky env.txt" is read after
// this: a line there wins (OT_FORM=phone, XBOX_HD_TEXTURES=0, ...).
// Design: docs/android/TABLET.md, docs/android/TEXTURE-PACKS.md.
package com.opentricky.phone;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.content.res.AssetManager;
import android.system.Os;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

final class DeviceSetup {
    private static final String TAG = "OpenTricky";
    private static final String ENV = "SSX Tricky env.txt";

    private DeviceSetup() {}

    static void apply(Activity a) {
        try {
            int sw = a.getResources().getConfiguration().smallestScreenWidthDp;
            boolean tablet = sw >= 600;
            File dir = a.getExternalFilesDir(null);
            setenv("OT_FORM", tablet ? "tablet" : "phone");
            Log.i(TAG, "device: smallest width " + sw + " dp: " + (tablet ? "tablet" : "phone"));
            if (dir == null) return;
            if (tablet) firstRun(a.getAssets(), dir);
            hdPack(a, dir);
        } catch (Throwable t) {
            Log.w(TAG, "device setup: " + t);
        }
    }

    private static void setenv(String k, String v) {
        try {
            Os.setenv(k, v, false);
        } catch (Exception e) {
            Log.w(TAG, "setenv " + k + ": " + e);
        }
    }

    // The tablet's own first-run files; a file already there stays (yours).
    private static void firstRun(AssetManager am, File dir) {
        for (String n : new String[] { ENV, "settings.ini" }) {
            File out = new File(dir, n);
            if (out.exists()) continue;
            try (InputStream in = am.open("tablet/" + n); OutputStream o = new FileOutputStream(out)) {
                byte[] b = new byte[16384];
                int k;
                while ((k = in.read(b)) > 0) o.write(b, 0, k);
                Log.i(TAG, "device: the tablet's " + n + " written");
            } catch (Exception e) {
                Log.w(TAG, "device: tablet " + n + ": " + e);
                out.delete();
            }
        }
    }

    // A line KEY=VALUE of "SSX Tricky env.txt" (the game reads the file only
    // after this runs); def when the file or the line is not there.
    private static String envLine(File dir, String key, String def) {
        try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(new File(dir, ENV)))) {
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith(key + "=")) return line.substring(key.length() + 1).trim();
            }
        } catch (Exception e) {
            // first run: not there yet
        }
        return def;
    }

    // An HD pack in files/hd: a memory budget the device can carry, and with
    // OT_HD_AUTO=1 the pack itself. The loader decodes the pack's BC7 to RGBA8
    // (about 1.4 MB a 512x512 texture with its mipmaps) and drops the least
    // recently used over the budget.
    private static void hdPack(Context c, File dir) {
        File hd = new File(dir, "hd");
        String[] list = hd.isDirectory() ? hd.list() : null;
        if (list == null || list.length == 0) return;
        ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        long gb10 = 0;
        if (am != null) {
            am.getMemoryInfo(mi);
            gb10 = mi.totalMem * 10 / (1024L * 1024L * 1024L);   // GB x 10 (6 GB reads ~5.5)
        }
        int mb = gb10 >= 90 ? 1024 : gb10 >= 50 ? 768 : gb10 >= 35 ? 384 : 0;
        if (mb == 0) {
            Log.i(TAG, "device: HD pack found, but " + gb10 / 10.0 + " GB of RAM is too little: not used "
                    + "(XBOX_HD_TEXTURES in env.txt forces it)");
            return;
        }
        setenv("XBOX_HD_TEXTURES_MB", Integer.toString(mb));
        // Under 9 GB, textures at most 512: the pack's 187 textures at 1024 then
        // take a quarter of the memory each (the whole pack 2.2 GB, not 2.9).
        if (gb10 < 90) setenv("XBOX_HD_TEXTURES_MAXDIM", "512");
        boolean auto = "1".equals(envLine(dir, "OT_HD_AUTO", "0"));
        if (auto) setenv("XBOX_HD_TEXTURES", hd.getAbsolutePath());
        Log.i(TAG, "device: HD pack in " + hd + " (" + list.length + " files), " + mb + " MB for it" + (gb10 < 90 ? ", at most 512 px" : "") + " ("
                + gb10 / 10.0 + " GB RAM), " + (auto ? "used (OT_HD_AUTO=1)"
                : "not used: OT_HD_AUTO=1 or XBOX_HD_TEXTURES in env.txt turns it on"));
    }
}
