// SPDX-License-Identifier: MIT
// Copyright (c) 2026 heatmzr
// Host test for com.opentricky.phone.AudioMix.judge() and piidOf(): how the
// game tells another app's music from its own in Android's anonymised player
// list. Runs on a PC with any JDK; android.jar is needed only to compile.
//   javac -cp <sdk>/platforms/android-NN/android.jar -d out \
//         port/android/java/com/opentricky/phone/AudioMix.java port/tests/AudioMixJudgeTest.java
//   java -cp out;<sdk>/platforms/android-NN/android.jar com.opentricky.phone.AudioMixJudgeTest
package com.opentricky.phone;

import java.util.Arrays;

public final class AudioMixJudgeTest {
    private static int fails;

    private static void check(String what, int[] got, int others, int own, int piid) {
        boolean ok = got[0] == others && got[1] == own && got[2] == piid;
        System.out.println((ok ? "ok   " : "FAIL ") + what + "  got " + Arrays.toString(got)
                + (ok ? "" : "  want [" + others + ", " + own + ", " + piid + "]"));
        if (!ok) fails++;
    }

    private static int[] ids(int... p) { return p; }

    public static void main(String[] a) {
        // the text Android prints for an anonymised entry
        String anon = "AudioPlaybackConfiguration piid:2087 deviceIds:[] type:unknown u/pid:-1/-1 state:started";
        check("piid from toString", new int[] { AudioMix.piidOf(anon), 0, 0 }, 2087, 0, 0);
        check("piid missing", new int[] { AudioMix.piidOf("no id here"), 0, 0 }, -1, 0, 0);

        // uids shown (the emulator, Android 14)
        check("uid: game + music", AudioMix.judge(ids(10, 11), 1, true, true, false, -1), 1, 1, -1);
        check("uid: game alone", AudioMix.judge(ids(10), 1, true, true, false, -1), 0, 1, -1);

        // default, uids hidden (a real phone)
        check("assumed: game + music", AudioMix.judge(ids(10, 11), 0, false, true, false, -1), 1, 1, -1);
        check("assumed: game alone", AudioMix.judge(ids(10), 0, false, true, false, -1), 0, 1, -1);
        // the failure seen on a phone that this guards against: only one of two players listed
        check("assumed: music alone listed (game left out) -> missed",
                AudioMix.judge(ids(11), 0, false, true, false, -1), 0, 1, -1);
        check("assumed: in the background", AudioMix.judge(ids(11), 0, false, false, false, -1), 1, 0, -1);

        // newest: music app already playing (id 5) when the game's stream starts (id 9)
        int[] r = AudioMix.judge(ids(5, 9), 0, false, true, true, -1);
        check("newest: learns the game's id", r, 1, 1, 9);
        check("newest: game's player left out -> music still seen",
                AudioMix.judge(ids(5), 0, false, true, true, 9), 1, 0, 9);
        check("newest: music stops", AudioMix.judge(ids(9), 0, false, true, true, 9), 0, 1, 9);
        check("newest: game's stream made again (device change)",
                AudioMix.judge(ids(5, 12), 0, false, true, true, 9), 1, 1, 12);
        check("newest: music app started after the game", AudioMix.judge(ids(9, 14), 0, false, true, true, 9), 1, 1, 9);
        check("newest: nothing listed", AudioMix.judge(ids(), 0, false, true, true, 9), 0, 0, 9);
        // a known limit: the game's player listed with no id known yet and no music
        check("newest: game alone at the start", AudioMix.judge(ids(9), 0, false, true, true, -1), 0, 1, 9);

        System.out.println(fails == 0 ? "all passed" : fails + " failed");
        System.exit(fails == 0 ? 0 : 1);
    }
}
