// SPDX-License-Identifier: GPL-3.0-only
// OpenTricky for Meta Quest: SDL's activity, loading the game's library
// (libmain.so, which calls into the OpenXR loader itself: port/src/quest/ot_xr.c).
package com.opentricky.quest;

import org.libsdl.app.SDLActivity;

public class QuestActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "openxr_loader", "main" };
    }
}
