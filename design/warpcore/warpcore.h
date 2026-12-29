#ifndef WARPCORE_H
#define WARPCORE_H

/* Splash renderer.
 *
 * Compile design/warpcore/warpcore.c exactly once, freestanding, and draw by
 * calling warpcore_draw. The .c file has no libc, no timer and no framebuffer
 * of its own. Contract and call sketch: design/warpcore/README.md.
 *
 * rgb is logical 0x00RRGGBB (red in bits 16..23). The callback replaces pixels;
 * it does not blend. Coordinates are canvas pixels, origin top-left, y downward.
 * Every rectangle already lies inside the canvas.
 *
 * Phase WARP_ONLINE (and only that value) draws "WARPCORE ONLINE" with the core
 * already lit, at every elapsed_ms including 0. Any other phase draws
 * "POWERING UP WARPCORE" and loops the impulses every WARP_PERIOD_MS.
 * Pass the real milliseconds since the splash appeared. Do not wait for a frame.
 */

#include <stdint.h>

enum {
    WARP_POWERING = 0,
    WARP_ONLINE = 1
};

enum {
    WARP_DESIGN_W = 180,
    WARP_DESIGN_H = 320,
    WARP_NATIVE_W = 1440,
    WARP_NATIVE_H = 2560,
    WARP_CANVAS_MAX = 8192,
    WARP_PERIOD_MS = 2400,
    WARP_TRAVEL_END_MS = 1680,
    WARP_BLOOM_FULL_MS = 1800,
    WARP_FADE_START_MS = 2100,
    WARP_GAP_START_MS = 2220,
    WARP_SAMPLE_BEGIN_MS = 0,
    WARP_SAMPLE_APPROACH_MS = 1260,
    WARP_SAMPLE_MEET_MS = 1860
};

/* Logical colours. 0xFFAF63 is lab_shell amber(). 0xFFD18A is the ship
 * collector. The others belong to this splash. */
enum {
    WARP_BLACK = 0x000000u,
    WARP_BORE = 0x1a110cu,
    WARP_WALL = 0x3a2616u,
    WARP_EDGE = 0x6e4a2cu,
    WARP_RING = 0x9a6236u,
    WARP_DIM = 0x684028u,
    WARP_BODY = 0xcc7a38u,
    WARP_AMBER = 0xffaf63u,
    WARP_BRIGHT = 0xffd18au,
    WARP_HOT = 0xfff4dcu
};

/* Design-grid cells at the native 8 px pitch. The meeting line is the top of
 * cell WARP_MID_Y, which is pixel row 1280 on the 2560-tall panel. */
enum {
    WARP_HOUSING_X = 78,
    WARP_HOUSING_Y = 52,
    WARP_HOUSING_W = 24,
    WARP_HOUSING_H = 216,
    WARP_BORE_X = 82,
    WARP_BORE_Y = 56,
    WARP_BORE_W = 16,
    WARP_BORE_H = 208,
    WARP_CAP_H = 4,
    WARP_TEXT_Y = 286,
    WARP_MID_X = 90,
    WARP_MID_Y = 160
};

typedef void (*warpcore_rect_fn)(void *user, int x, int y, int w, int h, uint32_t rgb);

typedef struct warpcore_canvas {
    int width;
    int height;
    void *user;
    warpcore_rect_fn rect;
} warpcore_canvas;

void warpcore_draw(const warpcore_canvas *canvas, uint64_t elapsed_ms, int phase);

#endif
