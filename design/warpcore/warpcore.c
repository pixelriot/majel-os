#ifndef WARPCORE_C
#define WARPCORE_C

/* Freestanding splash. One rectangle callback, no buffer, no clock, no libc. */

#include "warpcore.h"

enum {
    ROT_STEP_MS = 120,
    IMPULSE_H = 20,
    HELIX_W = 4,
    BLOOM_H = 10,
    BLOOM_PAD = 2,
    BLOOM_HOT = 200
};

_Static_assert(sizeof("POWERING UP WARPCORE") == 21, "powering label");
_Static_assert(sizeof("WARPCORE ONLINE") == 16, "online label");
_Static_assert(WARP_NATIVE_W == WARP_DESIGN_W * 8, "native width");
_Static_assert(WARP_NATIVE_H == WARP_DESIGN_H * 8, "native height");
_Static_assert(WARP_HOUSING_X + WARP_HOUSING_W / 2 == WARP_MID_X, "housing centre");
_Static_assert(WARP_BORE_X + WARP_BORE_W / 2 == WARP_MID_X, "bore centre");
_Static_assert(WARP_HOUSING_Y + WARP_HOUSING_H / 2 == WARP_MID_Y, "housing midline");
_Static_assert(WARP_BORE_Y + WARP_BORE_H / 2 == WARP_MID_Y, "bore midline");
_Static_assert(WARP_BORE_Y == WARP_HOUSING_Y + WARP_CAP_H, "top cap");
_Static_assert(WARP_BORE_Y + WARP_BORE_H == WARP_HOUSING_Y + WARP_HOUSING_H - WARP_CAP_H, "bottom cap");
_Static_assert(WARP_BORE_X >= WARP_HOUSING_X, "bore inside housing");
_Static_assert(WARP_BORE_X + WARP_BORE_W <= WARP_HOUSING_X + WARP_HOUSING_W, "bore inside housing");
_Static_assert(WARP_TEXT_Y >= WARP_HOUSING_Y + WARP_HOUSING_H, "caption below the core");
_Static_assert(WARP_TEXT_Y + 7 <= WARP_DESIGN_H, "caption on the grid");
_Static_assert((WARP_DESIGN_W - 20 * 6) / 2 == 30, "powering caption");
_Static_assert((WARP_DESIGN_W - 15 * 6) / 2 == 45, "online caption");
_Static_assert(WARP_SAMPLE_APPROACH_MS < WARP_TRAVEL_END_MS, "approach while travelling");
_Static_assert(WARP_SAMPLE_MEET_MS >= WARP_BLOOM_FULL_MS && WARP_SAMPLE_MEET_MS < WARP_FADE_START_MS, "meet while lit");
_Static_assert(WARP_TRAVEL_END_MS < WARP_BLOOM_FULL_MS, "travel");
_Static_assert(WARP_BLOOM_FULL_MS < WARP_FADE_START_MS, "hold");
_Static_assert(WARP_FADE_START_MS < WARP_GAP_START_MS, "fade");
_Static_assert(WARP_GAP_START_MS < WARP_PERIOD_MS, "gap");
_Static_assert(WARP_BORE_H / 2 > IMPULSE_H, "room to travel");
_Static_assert(BLOOM_H % 2 == 0, "bloom centres on the meeting line");
_Static_assert(WARP_BORE_X - BLOOM_PAD >= WARP_HOUSING_X, "bloom inside housing");
_Static_assert(WARP_BORE_X + WARP_BORE_W + BLOOM_PAD <= WARP_HOUSING_X + WARP_HOUSING_W, "bloom inside housing");
_Static_assert(WARP_MID_Y - BLOOM_H / 2 >= WARP_HOUSING_Y, "bloom inside housing");
_Static_assert(WARP_MID_Y + BLOOM_H / 2 <= WARP_HOUSING_Y + WARP_HOUSING_H, "bloom inside housing");
_Static_assert(HELIX_W >= 1 && HELIX_W < (int)WARP_BORE_W, "helix contrast");

static void fill(const warpcore_canvas *c, int x, int y, int w, int h, uint32_t rgb) {
    if (w < 1 || h < 1) return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (w < 1 || h < 1 || x >= c->width || y >= c->height) return;
    if (w > c->width - x) w = c->width - x;
    if (h > c->height - y) h = c->height - y;
    c->rect(c->user, x, y, w, h, rgb);
}

static void block(const warpcore_canvas *c, int ox, int oy, int cell,
                   int gx, int gy, int gw, int gh, uint32_t rgb) {
    fill(c, ox + gx * cell, oy + gy * cell, gw * cell, gh * cell, rgb);
}

/* Glyph bits copied from boot/console.h. Bit 4 of each row is the left pixel. */
static const unsigned char *glyph(unsigned char ch) {
    switch (ch) {
    case 'A': {
        static const unsigned char g[7] = {14, 17, 17, 31, 17, 17, 17};
        return g;
    }
    case 'C': {
        static const unsigned char g[7] = {15, 16, 16, 16, 16, 16, 15};
        return g;
    }
    case 'E': {
        static const unsigned char g[7] = {31, 16, 16, 30, 16, 16, 31};
        return g;
    }
    case 'G': {
        static const unsigned char g[7] = {15, 16, 16, 23, 17, 17, 15};
        return g;
    }
    case 'I': {
        static const unsigned char g[7] = {31, 4, 4, 4, 4, 4, 31};
        return g;
    }
    case 'L': {
        static const unsigned char g[7] = {16, 16, 16, 16, 16, 16, 31};
        return g;
    }
    case 'N': {
        static const unsigned char g[7] = {17, 25, 25, 21, 19, 19, 17};
        return g;
    }
    case 'O': {
        static const unsigned char g[7] = {14, 17, 17, 17, 17, 17, 14};
        return g;
    }
    case 'P': {
        static const unsigned char g[7] = {30, 17, 17, 30, 16, 16, 16};
        return g;
    }
    case 'R': {
        static const unsigned char g[7] = {30, 17, 17, 30, 20, 18, 17};
        return g;
    }
    case 'U': {
        static const unsigned char g[7] = {17, 17, 17, 17, 17, 17, 14};
        return g;
    }
    case 'W': {
        static const unsigned char g[7] = {17, 17, 17, 21, 21, 21, 10};
        return g;
    }
    default:
        return 0;
    }
}

static void draw_label(const warpcore_canvas *c, int ox, int oy, int cell, int online) {
    const char *s = online ? "WARPCORE ONLINE" : "POWERING UP WARPCORE";
    uint32_t color = online ? (uint32_t)WARP_BRIGHT : (uint32_t)WARP_AMBER;
    int n = 0;
    while (s[n] != 0) n++;
    int x = (WARP_DESIGN_W - n * 6) / 2;
    for (int i = 0; i < n; i++) {
        const unsigned char *g = glyph((unsigned char)s[i]);
        if (!g) continue;
        for (int row = 0; row < 7; row++) {
            int col = 0;
            while (col < 5) {
                if ((g[row] & (16 >> col)) == 0) {
                    col++;
                    continue;
                }
                int start = col;
                while (col < 5 && (g[row] & (16 >> col)) != 0) col++;
                block(c, ox, oy, cell, x + i * 6 + start, WARP_TEXT_Y + row,
                      col - start, 1, color);
            }
        }
    }
}

static int imod(int v, int m) {
    int r = v % m;
    if (r < 0) r += m;
    return r;
}

typedef struct scene {
    int online;
    int travel;
    int bloom;
    int impulse;
    int rot;
} scene;

static scene scene_of(uint64_t elapsed_ms, int phase) {
    scene s;
    s.online = phase == WARP_ONLINE;
    if (s.online) {
        s.travel = 1000;
        s.bloom = 255;
        s.impulse = 0;
        s.rot = 0;
        return s;
    }
    uint32_t u = (uint32_t)(elapsed_ms % (uint64_t)WARP_PERIOD_MS);
    s.rot = (int)((u / (uint32_t)ROT_STEP_MS) % (uint32_t)WARP_BORE_W);
    if (u < (uint32_t)WARP_TRAVEL_END_MS) {
        s.travel = (int)(u * 1000u / (uint32_t)WARP_TRAVEL_END_MS);
        s.bloom = 0;
        s.impulse = 2;
    } else if (u < (uint32_t)WARP_BLOOM_FULL_MS) {
        s.travel = 1000;
        s.bloom = (int)((u - (uint32_t)WARP_TRAVEL_END_MS) * 255u /
                        (uint32_t)(WARP_BLOOM_FULL_MS - WARP_TRAVEL_END_MS));
        s.impulse = 2;
    } else if (u < (uint32_t)WARP_FADE_START_MS) {
        s.travel = 1000;
        s.bloom = 255;
        s.impulse = 2;
    } else if (u < (uint32_t)WARP_GAP_START_MS) {
        s.travel = 1000;
        s.bloom = (int)(((uint32_t)WARP_GAP_START_MS - u) * 255u /
                        (uint32_t)(WARP_GAP_START_MS - WARP_FADE_START_MS));
        s.impulse = 1;
    } else {
        s.travel = 0;
        s.bloom = 0;
        s.impulse = 0;
        s.rot = 0;
    }
    return s;
}

static void draw_core(const warpcore_canvas *c, int ox, int oy, int cell) {
    block(c, ox, oy, cell, WARP_HOUSING_X, WARP_HOUSING_Y, WARP_HOUSING_W, WARP_HOUSING_H, WARP_WALL);
    block(c, ox, oy, cell, WARP_BORE_X - 1, WARP_BORE_Y, 1, WARP_BORE_H, WARP_EDGE);
    block(c, ox, oy, cell, WARP_BORE_X + WARP_BORE_W, WARP_BORE_Y, 1, WARP_BORE_H, WARP_EDGE);
    for (int y = WARP_BORE_Y; y < WARP_BORE_Y + WARP_BORE_H; y += 8)
        block(c, ox, oy, cell, WARP_HOUSING_X, y, WARP_HOUSING_W, 1, WARP_RING);
    block(c, ox, oy, cell, WARP_HOUSING_X, WARP_HOUSING_Y, WARP_HOUSING_W, WARP_CAP_H, WARP_RING);
    block(c, ox, oy, cell, WARP_HOUSING_X, WARP_HOUSING_Y + WARP_HOUSING_H - WARP_CAP_H,
          WARP_HOUSING_W, WARP_CAP_H, WARP_RING);
    block(c, ox, oy, cell, WARP_BORE_X, WARP_BORE_Y, WARP_BORE_W, WARP_BORE_H, WARP_BORE);
}

static void draw_impulse(const warpcore_canvas *c, int ox, int oy, int cell,
                         int y0, int rot, int sign, int kind) {
    uint32_t body = kind == 2 ? (uint32_t)WARP_BODY : (uint32_t)WARP_DIM;
    for (int i = 0; i < IMPULSE_H; i++) {
        block(c, ox, oy, cell, WARP_BORE_X, y0 + i, WARP_BORE_W, 1, body);
        if (kind != 2) continue;
        int start = sign > 0 ? imod(i + rot, WARP_BORE_W) : imod(rot - i, WARP_BORE_W);
        for (int k = 0; k < HELIX_W; k++) {
            int col = start + k;
            if (col >= WARP_BORE_W) col -= WARP_BORE_W;
            block(c, ox, oy, cell, WARP_BORE_X + col, y0 + i, 1, 1, WARP_BRIGHT);
        }
    }
}

static void draw_bloom(const warpcore_canvas *c, int ox, int oy, int cell, int bloom) {
    if (bloom <= 0) return;
    int large = bloom >= BLOOM_HOT;
    int h = large ? BLOOM_H : 6;
    int pad = large ? BLOOM_PAD : 0;
    block(c, ox, oy, cell, WARP_BORE_X - pad, WARP_MID_Y - h / 2,
          WARP_BORE_W + pad * 2, h, large ? (uint32_t)WARP_HOT : (uint32_t)WARP_BRIGHT);
}

static void draw_scene(const warpcore_canvas *c, int ox, int oy, int cell, scene s) {
    draw_core(c, ox, oy, cell);
    if (s.impulse) {
        int span = WARP_BORE_H / 2 - IMPULSE_H;
        int offset = span * s.travel / 1000;
        int top = WARP_BORE_Y + offset;
        int bot = WARP_BORE_Y + WARP_BORE_H - IMPULSE_H - offset;
        draw_impulse(c, ox, oy, cell, top, s.rot, 1, s.impulse);
        draw_impulse(c, ox, oy, cell, bot, s.rot, -1, s.impulse);
    }
    draw_bloom(c, ox, oy, cell, s.bloom);
    draw_label(c, ox, oy, cell, s.online);
}

void warpcore_draw(const warpcore_canvas *canvas, uint64_t elapsed_ms, int phase) {
    if (!canvas || !canvas->rect) return;
    if (canvas->width < 1 || canvas->height < 1) return;
    if (canvas->width > WARP_CANVAS_MAX || canvas->height > WARP_CANVAS_MAX) return;
    fill(canvas, 0, 0, canvas->width, canvas->height, WARP_BLACK);
    int cell_x = canvas->width / WARP_DESIGN_W;
    int cell_y = canvas->height / WARP_DESIGN_H;
    int cell = cell_x < cell_y ? cell_x : cell_y;
    if (cell < 1) return;
    int ox = (canvas->width - WARP_DESIGN_W * cell) / 2;
    int oy = (canvas->height - WARP_DESIGN_H * cell) / 2;
    draw_scene(canvas, ox, oy, cell, scene_of(elapsed_ms, phase));
}

#endif
