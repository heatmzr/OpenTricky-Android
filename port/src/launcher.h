/*
 * launcher.h -- the game's settings file. The launcher itself is
 * OpenTricky.exe, a separate program.
 *
 * The settings live in settings.ini, the file
 * of the settings registry (settings.h) that the separate launcher
 * (OpenTricky.exe) writes: beside the executables, or in
 * Documents\My Games\SSX Tricky when that folder cannot be written. The old
 * "SSX Tricky.ini" is not read. LauncherConfig is the game's view of it.
 */
#ifndef SSX_LAUNCHER_H
#define SSX_LAUNCHER_H

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#include "controls.h"

/* The last '\' or '/' of a path (Linux and the Switch use '/'), or NULL. */
static inline char *path_last_sep(char *p)
{
    char *a = strrchr(p, '\\'), *b = strrchr(p, '/');
    return a > b ? a : b;
}
static inline WCHAR *path_last_sep_w(WCHAR *p)
{
    WCHAR *a = wcsrchr(p, L'\\'), *b = wcsrchr(p, L'/');
    return a > b ? a : b;
}
/* HdTextures (settings.c k_hd_textures order): off, on (the pack, but the race HUD: HdHud). */
enum { LAUNCHER_HD_OFF, LAUNCHER_HD_ON };

typedef struct LauncherConfig {
    char iso[MAX_PATH];   /* disc image; empty until the player chooses one */
    char hdd[MAX_PATH * 3]; /* emulated hard disk folder, UTF-8 as in settings.ini: relative
                           * to the exe, or absolute; empty = automatic (launcher_save_kind) */
    int  width, height;   /* render resolution */
    int  aspect;          /* LAUNCHER_ASPECT_*: 4:3, 16:9 (the game's own widescreen
                           * mode), 21:9, 32:9, Auto (the monitor's shape) */
    int  wide_fov;        /* ASPECT_FOV_* (aspect.h): field of view wider than 16:9 */
    int  staged_wide;     /* 1: staged shots wide (aspect_set_staged; StagedShots=Wide) */
    float menu_2d;        /* MenuSize: menus' 2D size, 1 = as now (aspect_set_menu_2d) */
    float menu_zoomout;   /* MenuZoomOut: menus' 3D angle x k, 1 = the game's (aspect_set_menu_zoomout) */
    int  cinema_zoom;     /* 1: no race intro letterbox (aspect_set_cinema; CinemaBars=zoom) */
    int  loading_bars;    /* 1: loading screen bars to the edges (aspect_set_loading_bars; LoadingBars=wide) */
    int  hud_shape;       /* HUD_SHAPE_* (hud_anchor.h): race HUD in proportion or like the Xbox */
    int  hud_size;        /* index of the race HUD size (hud_anchor.h: 100, 90, 85, 80, 70 %) */
    int  fullscreen;      /* borderless; Alt+Enter toggles in game */
    int  aniso;           /* 0 = the game's own texture filtering, or 2/4/8/16 */
    int  msaa;            /* anti-aliasing samples: 1 (off), 2, 4, 8 */
    int  show_fps;        /* frame rate in the title bar */
    int  log_file;        /* write "<exe name>.log" for bug reports */
    ControlMap controls;  /* keyboard and controller bindings */
    /* The fork's own options ([Fork] in the .ini). Applied by
     * launcher_fork_apply() as the XBOX_* variables the code already reads;
     * a variable already set in the environment wins. */
    int  smaa;            /* 0 off, 1..4 = low, medium, high, ultra (XBOX_SMAA, _PRESET) */
    int  audio_queue;     /* XBOX_AUDIO_QUEUE: 2..20 buffers of 5.33 ms, default 8 */
    int  audio_out;       /* XBOX_AUDIO_OUTPUT: 0 auto (5.1 when the device has the speakers,
                           * default), 1 stereo, 2 5.1 */
    int  fps_cap;         /* XBOX_FPS_CAP: 60 (default), 120, 144, 240, -1 = unlimited,
                           * -2 = the monitor's refresh rate (XBOX_FPS_CAP=monitor) */
    int  sync;            /* XBOX_SYNC: 0 legacy (.ini only), 1 off, 2 vsync, 3 adaptive */
    int  soft_shadows;    /* XBOX_SOFT_SHADOWS: 0 = hard, as on Xbox (default), 1 = soft edges */
    int  shadow_width;    /* XBOX_SOFT_SHADOW_WIDTH: the soft edge's width in percent, 40..150, 100 (default) */
    int  menu_sounds;     /* the game's menu sounds in the launcher: 0 off, 1 low (default), 2 medium
                           * ([Launcher] MenuSounds; an old 1 = "on" becomes low) */
    int  launcher_music;  /* the game's title music, quietly, in the launcher ([Launcher] LauncherMusic, 1) */
    int  draw_dist;       /* XBOX_DRAW_DISTANCE: 0 Original (default), 1 Far, 2 Max */
    int  snow_look;       /* XBOX_SNOW_LOOK: 0 Original, 1 Soft = "ps2" (default) */
    int  weather;         /* XBOX_WEATHER: 0 Original, 1 PS2 = "ps2" (default) */
    char alt_tracks[24];  /* XBOX_ALTTRACKS: "off" (default) or a track pack folder name (alttracks.h) */
    char alt_lift[32];    /* XBOX_ALTTRACKS_LIFT: "off" (default) or a lift id of the pack (alttracks.h) */
    int  alt_liftride;    /* XBOX_ALTTRACKS_LIFTRIDE: 0 (default) or 1, lift to lift (alttracks.h) */
    int  xmas_hats;       /* XBOX_XMAS_HATS: 0 auto (default, in December), 1 on, 2 off (xmashats.h) */
    int  custom_look;     /* XBOX_CUSTOM_LOOK: 0 (default) or 1, "Custom Look" in Options (customlook.h) */
    int  guide;           /* OT_TOUCH_GUIDE, OT_VR_GUIDE: 0 off (default), 1 once, 2 every start, 3 hints only (extras.h) */
    int  far_land;        /* XBOX_FAR_LAND: 0 (default) or 1 (farland.h) */
    int  draw_pool;       /* XBOX_DRAW_POOL: 0 (default) or 1 (drawpool.h) */
    int  music_play;      /* OT_MUSIC_MENUS: 0 pause (default), 1 play (android/ot_audio_mix.c) */
    int  pack_races;      /* XBOX_ALTTRACKS_RACE: 0 (default) or 1 (alttracks.h) */
    int  pack_chairs;     /* XBOX_ALTTRACKS_CHAIRS: 0 (default) or 1 (alttracks.h) */
    int  lightmap_smooth; /* XBOX_LIGHTMAP_FILTER: 0 off (default), 1 = catmull (terrain lightmap) */
    int  render_scale;    /* XBOX_RENDER_SCALE: the 3D in percent, 50..200, 100 (default) = off */
    int  hd_hud;          /* XBOX_HD_HUD: 1 = the race HUD from the HD HUD files the game ships
                           * (hd-hud beside it; default), 0 = the game's own */
    int  hd_textures;     /* XBOX_HD_TEXTURES: LAUNCHER_HD_OFF (default), _ON (the pack, all
                           * but the race HUD, which is HdHud's: XBOX_HD_TEXTURES_HUD=0) */
    int  hd_menus;        /* XBOX_HD_TEXTURES_MENUS: 1 = menu pictures too (.ini only, default 0) */
    char hd_path[MAX_PATH]; /* the player's HD texture pack folder (absolute); empty = none chosen */
    int  menus;           /* XBOX_WIDE_MENUS: ASPECT_MENUS_169 or _43, default ASPECT_MENUS_DEFAULT;
                           * applied by aspect_set_menus() before aspect_init, not by launcher_fork_apply */
    int  btn_icons;       /* XBOX_BUTTON_ICONS: 0 Auto (default: Xbox modern until the pad
                           * type is detected), 1 Xbox modern, 2 PlayStation modern,
                           * 3 PS2 original (in a build without it: not offered, a saved one is Auto) */
    int  save_backup;     /* XBOX_SAVE_BACKUP: 1 = a copy of the previous save is kept (default) */
    int  smooth_legs;     /* XBOX_FPS_SMOOTH_LEGS: 1 = legs and board smoothed in a carve (display only;
                           * ADVANCED > SMOOTHING "Smoother legs in turns", default 1: on in Recommended,
                           * 0 in Original Xbox and Steam Deck) */
    int  smooth_seams;    /* XBOX_TERRAIN_BLEND=2 + _WIDTH=0.75 + XBOX_TERRAIN_CLAMP=2 (terrain_seams.c): 1 = softer lines between
                           * terrain pieces (display only; hidden SmoothTerrainSeams, default 1, 0 in Original Xbox) */
    int  unlock_all;      /* XBOX_UNLOCK_ALL: 1 = SaveProfile=unlockall, the game's own unlock-everything
                           * cheat on and the saves in <save folder>\UnlockAll (default 0, My save) */
} LauncherConfig;

/* XBOX_UNLOCK_ALL as the game runs with it (after launcher_fork_apply). */
int launcher_unlock_all(void);

/* A choice made in the game (Options > Extras, extras.c): into settings.ini,
 * only its own line. `id`: settings.h. 1 = written; 0 = nothing to write to, a
 * test run (main.c); -1 = it could not be written: then for this run only. */
int launcher_save_setting(int id, const char *value);
/* `name` was set before settings.ini was applied (the env file, the app's own
 * setup or the command line): it wins over settings.ini. */
int launcher_env_was_set(const char *name);

/* The separate save folder of the Unlock all profile, under the save folder. */
#define LAUNCHER_UNLOCK_ALL_DIR "UnlockAll"

/* Appends \UnlockAll to an absolute UTF-8 save folder and creates it, with
 * its parents. 0 (nothing appended) when the result would not fit in `sz`. */
int launcher_unlock_all_folder(char *save_u8, size_t sz);

/* The XBE entry point this executable was recompiled from. A disc image is
 * accepted only if its default.xbe has the same one: the translated code is
 * for exactly one build, and any other would crash rather than run. */
void launcher_init(uint32_t expected_entry_point);

/* Per-monitor DPI awareness, so windows are sized in real pixels. Call once,
 * before any window is created. */
void launcher_enable_dpi_awareness(void);

/* settings.ini as read at start (settings_locate), as an ANSI path. */
void launcher_config_path(char *out, size_t out_sz);
void launcher_log_path(char *out, size_t out_sz);     /* "<exe name>.log" beside settings.ini; a hidden game's: logs\ghost-prep.log */
/* Resolve the save folder setting to an absolute path (an empty setting is
 * automatic -- see launcher_save_kind), in UTF-8 for
 * xbox_path_init: the saves are opened through the wide file calls, so any
 * folder name works, accents and user names outside the code page included. */
void launcher_hdd_path(const LauncherConfig *cfg, char *out, size_t out_sz);
/* Which save folder applies. */
enum { LAUNCHER_SAVES_CHOSEN,      /* SaveFolder set in the .ini */
       LAUNCHER_SAVES_OLD_HDD,     /* hdd\ in the install root, with saves from an earlier version */
       LAUNCHER_SAVES_PORTABLE,    /* Saves\ in the install root (portable.txt) */
       LAUNCHER_SAVES_DOCUMENTS }; /* Documents\My Games\SSX Tricky\Saves */
int launcher_save_kind(const LauncherConfig *cfg);
/* Saves that 0.1.1 and earlier wrote to a misnamed folder (an accent in the
 * save folder's path, read the wrong way): copied into `save_u8` (UTF-8, from
 * launcher_hdd_path) when it has none yet. The old folder is kept; one line
 * in the log. */
void launcher_migrate_saves(const char *save_u8);
/* A path from settings.ini (disc image, HD pack): a relative one is relative
 * to the install root (settings_install_root, the folder of OpenTricky.exe),
 * not to the working folder; an absolute one or "" is copied as it is. */
void launcher_resolve_path(const char *path, char *out, size_t out_sz);
/* The install root, wide, without a trailing separator: the folder of OpenTricky.exe,
 * where CrashReports\ and Screenshots\ go when it can be written (each has a fallback). */
BOOL launcher_install_root_w(WCHAR *out, size_t n);
/* A player's game of this install is running (a named mutex, settings.h
 * settings_instance_name): the launcher's PLAY says so instead of starting a
 * second one. Only a mark, kept until the game ends: never a reason to stop.
 * A hidden game (XBOX_HIDDEN) makes none: the launcher closes its own. */
void launcher_mark_running(void);
/* Open a folder (created if missing) or a file in Explorer / its program. */
void launcher_open_path(HWND owner, const char *path, BOOL folder);
/* Display shapes. 21:9, 32:9 and Auto show the frame at the
 * resolution's own shape (3440x1440 = 2.389), with the game's widescreen
 * mode widened to it (aspect.h); 4:3 and 16:9 are the two original ones. */
enum { LAUNCHER_ASPECT_43, LAUNCHER_ASPECT_169, LAUNCHER_ASPECT_219,
       LAUNCHER_ASPECT_329, LAUNCHER_ASPECT_AUTO, LAUNCHER_ASPECT_COUNT };
const char *launcher_aspect_name(int aspect);       /* "4:3", ..., "Auto" (the .ini value) */
/* Presentation (LauncherConfig.sync / XBOX_SYNC): default of the launcher
 * and of a new .ini. Without the launcher (no XBOX_SYNC) the code keeps legacy. */
enum { LAUNCHER_SYNC_LEGACY, LAUNCHER_SYNC_OFF, LAUNCHER_SYNC_VSYNC, LAUNCHER_SYNC_ADAPTIVE };
#define LAUNCHER_SYNC_DEFAULT LAUNCHER_SYNC_VSYNC
double launcher_display_aspect(const LauncherConfig *cfg);  /* width / height shown */

void launcher_config_load(LauncherConfig *cfg);     /* the registry's defaults when missing or old */
/* The lines launcher_config_load printed (the file, how it was read, the
 * keys of the lines not used), again: for the log file, opened after them. */
void launcher_config_log(void);

/* Read only the fork options (the ones launcher_fork_apply sets)
 * of the settings.ini `ini` into cfg: the code's own defaults when there is
 * no such file or it is not a settings.ini v1. For main.c, XBOX_FORK_INI. */
void launcher_fork_load(LauncherConfig *cfg, const char *ini);
/* Set the XBOX_* variables for cfg's fork options, each one only
 * if the environment does not already have it, then print one line with the
 * effective values and where each came from. Call before anything reads them
 * (pass_tags_init, the first frame, the audio and kernel set-up).
 * source == NULL sets nothing and only reports the environment (test runs). */
void launcher_fork_apply(const LauncherConfig *cfg, const char *source);

/* TRUE if `path` is a disc image of the build this executable runs. On
 * failure `why` holds one sentence for the player. */
BOOL launcher_check_iso(const char *path, char *why, size_t why_sz);

#endif /* SSX_LAUNCHER_H */
