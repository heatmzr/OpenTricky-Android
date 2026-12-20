/* d3d8_video_fit: the game's movies without the game's own black border.
 *
 * SSX Tricky draws its movies (the intro, the DVD extras) into its 640x480
 * framebuffer with a black border round a smaller picture (about 576x384), as
 * it looked on a 4:3 TV. With Videos=fit (XBOX_VIDEO_FIT, the default) the
 * renderers show only the picture, as large as the screen allows and in its
 * own shape. Videos=original (XBOX_VIDEO_FIT=original or 0) is the old look.
 *
 * The picture's box is the non-black part of the movie frames, collected over
 * the first frames of a movie and then kept until the movie ends, so a dark
 * scene never makes it move. Until it is settled, and whenever it cannot be
 * trusted, the frame is drawn exactly as before (return 0). */
#ifndef D3D8_VIDEO_FIT_H
#define D3D8_VIDEO_FIT_H

#ifdef __cplusplus
extern "C" {
#endif

/* One movie frame: fb is the guest framebuffer, 32-bit B G R X, top-down
 * rows, pitch in bytes (NULL: the frame shown again, nothing is read).
 * Returns 1 and the picture's box as texture coordinates (u0, v0, u1, v1;
 * v from the top) when it should be cropped to that box, else 0. */
int d3d8_video_fit_uv(const void *fb, unsigned pitch, unsigned w, unsigned h, float uv[4]);

/* Once a present: video 1 when it showed a movie frame. After 30 presents in
 * a row without one the movie is over and the next movie starts afresh. */
void d3d8_video_fit_note_present(int video);

/* Forget the box at once (a renderer that knows the movie stopped). */
void d3d8_video_fit_reset(void);

#ifdef __cplusplus
}
#endif
#endif
