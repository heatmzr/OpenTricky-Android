/*
 * ot_android.c -- Android (Meta Quest) host: where the game's files live,
 * the log, "SSX Tricky env.txt" and the bundled resources.
 *
 * Everything is in the app's folder on the headset's shared storage,
 *   /sdcard/Android/data/com.opentricky.quest/files/
 * which a PC sees over USB (Quest: allow file access in the headset) or
 * `adb push` writes to without any storage permission:
 *
 *   game/default.xbe ...    your extracted SSX Tricky (USA) disc, or
 *   *.iso                   the disc image itself
 *   SSX Tricky env.txt      settings read at start (copied there on first run)
 *   settings.ini            optional, the same file as on PC
 *   Saves/                  saved games
 *   SSX Tricky.log          what the game reports (also in logcat, tag OpenTricky);
 *                           the five starts before: SSX Tricky.log.1 to .5
 *   res/                    the port's own pictures, unpacked from the APK
 *
 * The game's code sees this folder as the folder of its executable
 * ("SSX Tricky" inside it), as on the Switch and Linux.
 */
#if defined(__ANDROID__)
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <android/log.h>
#include <SDL.h>
#include <SDL_system.h>

#include "ot_posix.h"
#include "ot_unpack.h"
#include "ot_alpha1.h"

static char s_base[1024];

const char *ot_android_base(void)
{
    if (!s_base[0]) {
        const char *p = SDL_AndroidGetExternalStoragePath();
        if (!p || !*p) p = SDL_AndroidGetInternalStoragePath();
        snprintf(s_base, sizeof s_base, "%s", p ? p : "/sdcard/Android/data/com.opentricky.quest/files");
        mkdir(s_base, 0775);
    }
    return s_base;
}

/* GetModuleFileNameA: "<base>/SSX Tricky"; resources in "<base>/res". */
void ot_android_paths(void)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/SSX Tricky", ot_android_base());
    w32_set_module_path(p);
    snprintf(p, sizeof p, "%s/res", ot_android_base());
    w32_set_resource_dir(p);
}

/* ── Log: stdout and stderr to the log file and to logcat ─────────── */
static int s_log_fd = -1;

static void *log_pump(void *arg)
{
    int rd = (int)(intptr_t)arg;
    char buf[1024], line[1024];
    size_t ln = 0;
    ssize_t n, i;
    while ((n = read(rd, buf, sizeof buf)) > 0) {
        if (s_log_fd >= 0) (void)!write(s_log_fd, buf, (size_t)n);
        for (i = 0; i < n; i++) {
            if (buf[i] == '\n' || ln == sizeof line - 1) {
                line[ln] = 0;
                __android_log_write(ANDROID_LOG_INFO, "OpenTricky", line);
                ln = 0;
                if (buf[i] == '\n') continue;
            }
            line[ln++] = buf[i];
        }
    }
    return NULL;
}

/* The last LOG_KEEP starts keep their logs: "SSX Tricky.log.1" is the one
 * before this, .2 the one before that. */
#define LOG_KEEP 5
static void log_keep(const char *path)
{
    char from[1300], to[1300];
    int i;
    for (i = LOG_KEEP - 1; i >= 0; i--) {
        if (i) snprintf(from, sizeof from, "%s.%d", path, i);
        else snprintf(from, sizeof from, "%s", path);
        snprintf(to, sizeof to, "%s.%d", path, i + 1);
        (void)rename(from, to);             /* a missing one is fine */
    }
}

static void log_start(void)
{
    char path[1200];
    int fds[2];
    pthread_t th;
    snprintf(path, sizeof path, "%s/SSX Tricky.log", ot_android_base());
    log_keep(path);
    s_log_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
    if (pipe(fds) != 0) return;
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    dup2(fds[1], 1);
    dup2(fds[1], 2);
    close(fds[1]);
    if (pthread_create(&th, NULL, log_pump, (void *)(intptr_t)fds[0]) == 0) pthread_detach(th);
}

/* ── APK assets -> the files folder ───────────────────────────────── */

/* assets/<name>, whole (free() it), or NULL. */
static char *read_asset(const char *name, size_t *size)
{
    SDL_RWops *in = SDL_RWFromFile(name, "rb");
    Sint64 len;
    size_t got = 0, n;
    char *data;
    if (!in) return NULL;
    len = SDL_RWsize(in);
    data = len < 0 ? NULL : (char *)malloc((size_t)len + 1);
    while (data && got < (size_t)len && (n = SDL_RWread(in, data + got, 1, (size_t)len - got)) > 0) got += n;
    SDL_RWclose(in);
    if (!data || got != (size_t)len) {
        printf("[android] %s: could not be read from the app\n", name);
        free(data);
        return NULL;
    }
    *size = got;
    return data;
}

/* Copy assets/<name> to <base>/<name> when it is missing, or when `always`
 * and its content differs (the port's own files, which an update may change). */
static int copy_asset(const char *name, int always)
{
    char dst[1400], *data, *s;
    size_t got;
    struct stat st;
    int r;
    snprintf(dst, sizeof dst, "%s/%s", ot_android_base(), name);
    if (!always && stat(dst, &st) == 0) return 1;
    if (!(data = read_asset(name, &got))) return 0;
    if ((s = strrchr(dst, '/')) != NULL) { *s = 0; mkdir(dst, 0775); *s = '/'; }     /* parent folder */
    r = ot_unpack_write(dst, data, got);
    if (r < 0) printf("[android] %s: not written (%s)%s\n", dst, strerror(errno),
                      errno == ENOSPC ? ": the device is full" : "");
    free(data);
    return r >= 0;
}

/* assets/res_list.txt names every file of assets/res/ (the build writes it). */
static void unpack_resources(void)
{
    SDL_RWops *in = SDL_RWFromFile("res_list.txt", "rb");
    char *list, *line, *save = NULL;
    Sint64 size;
    int n = 0;
    if (!in) { printf("[android] no res_list.txt in the APK\n"); return; }
    size = SDL_RWsize(in);
    list = (char *)malloc((size_t)size + 1);
    if (!list) { SDL_RWclose(in); return; }
    SDL_RWread(in, list, 1, (size_t)size);
    list[size] = 0;
    SDL_RWclose(in);
    for (line = strtok_r(list, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        char name[512];
        if (!*line) continue;
        snprintf(name, sizeof name, "res/%s", line);
        n += copy_asset(name, 1);
    }
    free(list);
    printf("[android] %d resource file(s) in %s/res\n", n, ot_android_base());
}

/* An update from Alpha 1: its settings files, if nobody changed them, give way
 * to this version's (ot_alpha1.h). Saves and touch_layout.txt aren't touched. */
static void alpha1_file(const char *name, const char *copy_name, int ini)
{
    char path[1400], copy[1400], asset[64], *old, *data;
    size_t old_size, size;
    int tablet, r;
    snprintf(path, sizeof path, "%s/%s", ot_android_base(), name);
    if (!(old = ot_alpha1_read(path, ini, &old_size, &tablet))) return;
    snprintf(copy, sizeof copy, "%s/%s", ot_android_base(), copy_name);
    snprintf(asset, sizeof asset, "%s%s", tablet ? "tablet/" : "", name);
    if ((data = read_asset(asset, &size)) != NULL) {
        r = ot_alpha1_replace(path, copy, old, old_size, data, size);
        if (r > 0) printf("[android] %s: Alpha 1's, never changed: the new one written, the old one kept as %s\n", name, copy_name);
        else printf("[android] %s: Alpha 1's stays (%s)\n", name, strerror(errno));
        free(data);
    }
    free(old);
}

/* ── SSX Tricky env.txt: KEY=VALUE lines into the environment ──────── */
static void env_load(void)
{
    char path[1200], line[512];
    FILE *f;
    int n = 0;
    alpha1_file("SSX Tricky env.txt", "SSX Tricky env (Alpha 1).txt", 0);
    alpha1_file("settings.ini", "settings (Alpha 1).ini", 1);
    copy_asset("SSX Tricky env.txt", 0);           /* the default ones, first run only */
    copy_asset("settings.ini", 0);
    snprintf(path, sizeof path, "%s/SSX Tricky env.txt", ot_android_base());
    if (!(f = fopen(path, "r"))) { printf("[android] no %s: default settings\n", path); return; }
    while (fgets(line, sizeof line, f)) {
        char *k = line, *eq, *e;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '#' || *k == '\r' || *k == '\n' || !*k) continue;
        if (!(eq = strchr(k, '='))) continue;
        *eq = '\0';
        for (e = eq; e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) e[-1] = '\0';
        for (e = eq + 1; *e && *e != '\r' && *e != '\n'; e++) {}
        *e = '\0';
        if (!*k) continue;
        setenv(k, eq + 1, 1);
        printf("[android] env %s=%s\n", k, eq + 1);
        n++;
    }
    fclose(f);
    printf("[android] %d setting(s) from %s\n", n, path);
}

/* ── 180-degree menus: a wider menu camera on the curved screen ─
 * On the 180-degree curved screen (a picture 2:1 or wider, as ot_xr.c's
 * screen_curved) the game's menu camera looks magnified and the rider and
 * course carousels sit in the middle. MenuZoomOut 1.5 shows them at about
 * true scale across the curve (with ot_dome_warp's 115-degree warp). Used
 * only when settings.ini's picture is that wide, settings.ini has no
 * MenuZoomOut line of its own and the env has no XBOX_MENU_ZOOMOUT, so a
 * choice the player made always wins. A 16:9 or 4:3 picture (a flat
 * screen) is left as the game's. OT_QUEST_MENU_ZOOM=0 turns this off. */
static double ini_shape(const char *v)
{
    double a = 0.0, b = 0.0;
    if (sscanf(v, "%lf:%lf", &a, &b) == 2 && a > 0.0 && b > 0.0) return a / b;
    if (sscanf(v, "%lfx%lf", &a, &b) == 2 && a > 0.0 && b > 0.0) return a / b;
    return 0.0;
}
static void quest_menu_zoom_default(void)
{
    char path[1200], line[256];
    const char *off = getenv("OT_QUEST_MENU_ZOOM"), *cv = getenv("OT_XR_SCREEN_CURVE");
    double curve = cv ? atof(cv) : 2.0, shape = 0.0, res = 0.0;
    FILE *f;
    if (off && off[0] == '0') return;
    if (getenv("XBOX_MENU_ZOOMOUT")) return;
    if (curve <= 0.0) return;
    snprintf(path, sizeof path, "%s/settings.ini", ot_android_base());
    if (!(f = fopen(path, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        const char *k = line;
        while (*k == ' ' || *k == '\t') k++;
        if (strncmp(k, "MenuZoomOut", 11) == 0) { fclose(f); return; }
        if (strncmp(k, "ScreenShape=", 12) == 0) shape = ini_shape(k + 12);
        if (strncmp(k, "Resolution=", 11) == 0) res = ini_shape(k + 11);
    }
    fclose(f);
    if (shape <= 0.0) shape = res;      /* ScreenShape "auto" or missing: the picture's own */
    if (shape < curve) return;
    setenv("XBOX_MENU_ZOOMOUT", "1.5", 1);
    printf("[android] menus: wider 3D view on the curved screen (MenuZoomOut 1.5, picture %.2f:1; OT_QUEST_MENU_ZOOM=0 for the game's)\n", shape);
}

void ot_android_init(void)
{
    log_start();
    printf("Tricky Unbound starting; files in %s\n", ot_android_base());
    env_load();
    quest_menu_zoom_default();
    unpack_resources();
    {   /* your designs (nv2a_designs.c): the "designs" folder, made here */
        char p[1200];
        snprintf(p, sizeof p, "%s/designs", ot_android_base());
        mkdir(p, 0775);
        if (!getenv("XBOX_DESIGNS")) setenv("XBOX_DESIGNS", p, 1);
    }
    {   /* the disc: a "game" folder or an .iso beside it */
        char p[1200], iso[1200];
        struct stat st;
        snprintf(p, sizeof p, "%s/game/default.xbe", ot_android_base());
        if (stat(p, &st) != 0 && !ot_find_iso(iso, sizeof iso))
            printf("[android] no game yet: put your SSX Tricky (USA) disc in %s "
                   "(a \"game\" folder with default.xbe, or the .iso)\n", ot_android_base());
    }
}

#endif /* __ANDROID__ */
