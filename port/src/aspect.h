/*
 * aspect -- display shapes wider than 16:9 (fork).
 *
 * The title already renders "Hor+" in its widescreen mode: told by the
 * dashboard setting that the TV is 16:9, Renderer_SetScreenMode (0xF9EA0,
 * screen mode 2) sets the renderer's x-scale [this+0x53C] to 0.75, and the
 * perspective projection divides its aspect by it -- vertical field of view
 * unchanged, more on the sides (SceneView_RenderPass 0xFFB50 ; the camera
 * setup 0xFE770 reads it too). Orthographic views (HUD, menus) do not.
 *
 * For a shape A wider than 16:9 the x-scale becomes (4/3) / A: the hook on
 * 0xF9EA0 runs the title's own function, then rewrites [this+0x53C] in
 * mode 2. The host shows the frame at A (d3d8_SetHostAspect).
 *
 *   aspect_init(A)   A = width / height, from the launcher or XBOX_ASPECT.
 *                    4:3, 16:9 or 0: hook not installed, nothing changes.
 *   XBOX_ASPECT      direct mode (tests): "21:9", "32:9", "auto" (the
 *                    resolution's own shape, XBOX_RENDER) or a number;
 *                    implies the title's widescreen mode.
 *
 * Field of view on wide screens. The title keeps its vertical field
 * of view (82.7 degrees in a race) and Hor+ adds the sides, so at 21:9 and
 * 32:9 the horizontal one reaches 129 and 145 degrees and things near the
 * edges stretch (x2.33 and x3.29, against x1.84 at 16:9). A hook on
 * Matrix_BuildPerspectiveProjection (0x17770D: out, fov, aspect, near, far ;
 * every perspective view goes through it, so the culling and the lens flare
 * follow) narrows the vertical fov when the aspect is wider than 16:9:
 *   NoStretch  the horizontal fov stays the 16:9 one (default): the wider
 *              screen shows the same width of the world, a little less
 *              height, and the edges stretch no more than at 16:9 ;
 *   Balanced   the horizontal fov halfway between that and Hor+ ;
 *   Full       Hor+, as for the aspect above.
 *   XBOX_WIDE_FOV  nostretch | balanced | full ; wins over the launcher.
 * The title sizes its particles in pixels from their distance, not from
 * the projection, so the narrowed view would shrink them against the scene
 * (x0.75 at 21:9, x0.5 at 32:9, NoStretch): the hook hands the zoom to the
 * translator (d3d8_SetPointZoom), which scales the program's point size.
 *
 * Follow camera. NoStretch's zoom (z = A / (16/9)) also made the
 * rider z times bigger. The follow camera now backs off: the title's camera
 * runs as is, then the eye left for the view moves back along the view axis
 * by (z - 1) times the depth of the camera's pivot (on the rider's body), and
 * goes through the title's own collision check (ground, then pivot -> eye
 * against walls and tunnels) ; the title's eye is put back before its next
 * update (hooks on 0x75DE0, 0x759F0, 0x78DE0). The rider keeps its 16:9
 * size and place on screen. Balanced and Full: camera as the title.
 *   XBOX_WIDE_CAMERA=0      keeps the close camera in NoStretch.
 *   XBOX_WIDE_CAMERA_LOG=1  (tests) pivot depth, intended and actual move, 1 tick in 15.
 */
#ifndef FORK_ASPECT_H
#define FORK_ASPECT_H

extern int g_aspect_hook_on;
extern int g_aspect_menus43;      /* 1: menus at 4:3, see ASPECT_MENUS_* */
extern int g_aspect_menus_wide;   /* 1: menus wide (Hor+), see ASPECT_MENUS_WIDE */
extern int g_aspect_cinema_zoom;  /* 1: the race intro's letterbox not drawn (aspect_set_cinema) */
extern int g_aspect_staged_wide;  /* 1: staged shots wide (Hor+), see aspect_set_staged */
extern int g_aspect_camera;                 /* follow camera backs off (XBOX_WIDE_CAMERA) */

/* 1 if A needs the title's widescreen mode (anything wider than 4:3). */
int  aspect_init(double aspect);
/* Parses XBOX_ASPECT; render_w x render_h gives "auto" its shape. 0 = unset. */
double aspect_from_env(unsigned render_w, unsigned render_h);
void (*aspect_lookup(unsigned int xbox_va))(void);
/* The race camera's own field of view and distance (render only, the
 * tuning panel; XBOX_CAMERA_FOV / XBOX_CAMERA_DISTANCE in percent): the
 * angle's tangent times fov, the follow camera's eye moved back (or forth)
 * by (distance - 1) of its depth to the rider, on top of the ultra-wide
 * back-off. 1, 1 = the original. aspect_cam_hooks: the camera hooks are
 * handed out even at 16:9 / 4:3 (asked for by the panel, these variables or
 * the speed camera). */
void aspect_set_camera(float fov, float distance);
int  aspect_cam_hooks(void);
/* The frame about to be rendered (see hud_anchor.h): ASPECT_FRAME_WIDE,
 * ASPECT_FRAME_MENUS shown in the centred frame of the menus (the title's
 * 16:9 x-scale, or its 4:3 one with the menus at 4:3), ASPECT_FRAME_169 in
 * a centred 16:9 frame whatever the menus (the title's 16:9 x-scale). */
enum { ASPECT_FRAME_WIDE, ASPECT_FRAME_MENUS, ASPECT_FRAME_169, ASPECT_FRAME_HORPLUS };
/* ASPECT_FRAME_HORPLUS: an image out of the race shown wide (Menus=Wide, or a
 * staged shot with StagedShots=Wide): the wide x-scale, the field of view
 * Hor+ (Full) whatever FieldOfView says, no race camera settings, no speed
 * camera; the title's own eye (hud_anchor_image_wide is 0 for it). */
void aspect_frame(int mode);
/* 1: a shot the title stages is on screen (a camera script: the scenes
 * before the start and after the finish; not the replays, the race's wide
 * image): shown whole in the title's own frame, from the title's own eye. */
int  aspect_staged_shot(void);
/* Counts the ticks where the views' eyes changed source (the title's eye,
 * the follow camera's moved one): such a tick is a cut for the views'
 * interpolation above 60 fps (fps_cap.c). */
unsigned aspect_eye_epoch(void);

enum { ASPECT_FOV_NOSTRETCH, ASPECT_FOV_BALANCED, ASPECT_FOV_FULL, ASPECT_FOV_COUNT };
extern int g_aspect_fov;                    /* ASPECT_FOV_*, NoStretch by default */
const char *aspect_fov_name(int mode);      /* "NoStretch", "Balanced", "Full" (.ini values) */
int  aspect_fov_parse(const char *s, int fallback);
/* XBOX_WIDE_FOV when set, else `chosen`; call before aspect_init. */
void aspect_set_fov(int chosen);
/* Arguments of the last perspective projection built (fov as narrowed here, aspect, near, far): out[0..3].
 * 0 if none was built yet (the hook is on only for a display wider than 16:9 or a camera setting). Render
 * thread: for what is drawn over the 3D at a point of the scene. */
int  aspect_last_perspective(float out[4]);   /* not aspect_last_projection (speedfx.c) */

/* Menus out of a race on screens wider than 4:3:
 *   16:9  the title's own widescreen menus (art x1.33), in a centred 16:9
 *         frame beyond 16:9 ;
 *   4:3   the menus whole at 4:3, as drawn (3D and 2D at the title's 4:3
 *         x-scale), in a centred 4:3 frame from 16:9 up.
 * [Fork] Menus=16:9|4:3 in the .ini; XBOX_WIDE_MENUS=169|43 wins over it
 * (=0: no frame at all, everything stretched, tests). The race is the same
 * in both. ASPECT_MENUS_DEFAULT is the choice of a new player and of the
 * test runs with no variable: the one line to change to switch the default. */
enum { ASPECT_MENUS_169, ASPECT_MENUS_43, ASPECT_MENUS_WIDE, ASPECT_MENUS_COUNT };
#define ASPECT_MENUS_DEFAULT ASPECT_MENUS_43     /* 16:9 for the Xbox menus */
/*   Wide  (docs/WIDE-MENUS.md) the menus' 3D Hor+ to the screen's shape,
 *         their 2D at 4:3 in the centre, full-screen pictures at 4:3 unless
 *         an HD pack gives a "menuwide" picture; loading screens and videos
 *         in a centred 4:3 frame. Off unless chosen.
 * XBOX_WIDE_MENUS=wide. */
const char *aspect_menus_name(int mode);    /* "16:9", "4:3", "Wide" (.ini values) */
int  aspect_menus_parse(const char *s, int fallback);
/* XBOX_WIDE_MENUS when it names one, else `chosen`; call before aspect_init. */
void aspect_set_menus(int chosen);
/* Staged shots (the start gate's line-up, the fly-throughs, the scene after
 * the finish) wide, Hor+ from the title's eye, instead of a 16:9 frame:
 * [Display] StagedShots=Wide ; XBOX_WIDE_STAGED=1|0 wins. Off by default. */
void aspect_set_staged(int wide);
/* CinemaBars=zoom (XBOX_CINEMA_ZOOM=zoom or 1 wins): the letterbox the title
 * slides in and out at a race's start and end is not drawn; the 3D keeps the
 * whole screen. The band's picture scaled to fill the screen is the full
 * screen's own picture (the title keeps the vertical angle and only adds
 * width in the band), so nothing moves. */
void aspect_set_cinema(int zoom);
/* LoadingBars=wide (XBOX_LOADING_BARS=wide or 1 wins): with Menus=Wide, the
 * loading screen's black title and "loading..." bars carried out to the
 * screen's edges (hud_anchor.c). Off by default. */
extern int g_aspect_loading_bars;
void aspect_set_loading_bars(int wide);
/* MenuZoomOut (XBOX_MENU_ZOOMOUT wins): with Menus=Wide, the menus' 3D view
 * angle widened by k (tangents x k, 1 = the game's). For curved screens
 * (the Quest's 180-degree one), so the carousels spread at their own angles. */
extern float g_aspect_menu_zoomout;
void aspect_set_menu_zoomout(float k);
/* MenuSize (XBOX_MENU_2D_SIZE wins, 0.5..1 or a percentage): with Menus=Wide,
 * the menus' 2D (text, lists, frames) drawn at this size about the screen's
 * centre; 1 = as now. For curved screens, where the 4:3 block spans too wide
 * an angle (the Quest's 180-degree one: +-50 degrees at 1). */
extern float g_aspect_menu_2d;
void aspect_set_menu_2d(float s);
/* The horizontal angle (radians) of the last screen-shaped 3D projection
 * built (the menus with MenuZoomOut, or the race, after every adjustment of
 * hook_fov_0017770D; before the headset's eye projection), 0 if none yet.
 * Written on the render thread; a plain float read, safe from any thread.
 * For the Quest's dome warp (port/src/quest/ot_dome_warp.h). */
float aspect_view_hfov_rad(void);

#endif
