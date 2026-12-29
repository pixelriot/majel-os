/* Host checks for the warpcore splash. The glyph oracle is copied from
 * boot/console.h and is independent of warpcore.c. */
#include "warpcore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures, mark_calls;

static void mark(void *user, int x, int y, int w, int h, uint32_t rgb) {
    (void)user;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)rgb;
    mark_calls++;
}

static void expect(int cond, const char *msg) {
    checks++;
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        failures++;
    }
}

typedef struct surface {
    uint32_t *px;
    int w, h;
    int calls;
    int outside;
    int unaligned;
    int first_full;
    int native;
} surface;

static void bounds_only(void *user, int x, int y, int w, int h, uint32_t rgb) {
    surface *s = user;
    if (s->calls == 0)
        s->first_full = x == 0 && y == 0 && w == s->w && h == s->h && rgb == WARP_BLACK;
    s->calls++;
    if (x < 0 || y < 0 || w < 1 || h < 1 || x >= s->w || y >= s->h ||
        w > s->w - x || h > s->h - y)
        s->outside++;
}

static void paint(void *user, int x, int y, int w, int h, uint32_t rgb) {
    surface *s = user;
    if (s->calls == 0)
        s->first_full = x == 0 && y == 0 && w == s->w && h == s->h && rgb == WARP_BLACK;
    s->calls++;
    if (x < 0 || y < 0 || w < 1 || h < 1 || x >= s->w || y >= s->h ||
        w > s->w - x || h > s->h - y) {
        s->outside++;
        return;
    }
    if (s->native && ((x | y | w | h) & 7)) s->unaligned++;
    for (int row = y; row < y + h; row++) {
        uint32_t *dst = s->px + (size_t)row * (size_t)s->w + (size_t)x;
        for (int col = 0; col < w; col++) dst[col] = rgb;
    }
}

static void render(surface *s, uint64_t elapsed, int phase) {
    s->calls = s->outside = s->unaligned = s->first_full = 0;
    if (s->px && s->w > 0 && s->h > 0) {
        size_t n = (size_t)s->w * (size_t)s->h;
        for (size_t i = 0; i < n; i++) s->px[i] = 0xffffffffu;
    }
    warpcore_canvas c = {s->w, s->h, s, s->px ? paint : 0};
    warpcore_draw(&c, elapsed, phase);
}

static uint32_t at(const surface *s, int cx, int cy) {
    return s->px[(size_t)cy * 8u * (size_t)s->w + (size_t)cx * 8u];
}

static int known(uint32_t p) {
    switch (p) {
    case WARP_BLACK: case WARP_BORE: case WARP_WALL: case WARP_EDGE:
    case WARP_RING: case WARP_DIM: case WARP_BODY: case WARP_AMBER:
    case WARP_BRIGHT: case WARP_HOT:
        return 1;
    default:
        return 0;
    }
}

static const unsigned char *oracle(unsigned char ch) {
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

static int lit(const char *s, int cx, int cy) {
    int n = 0;
    while (s[n] != 0) n++;
    int x0 = (WARP_DESIGN_W - n * 6) / 2;
    if (cy < WARP_TEXT_Y || cy >= WARP_TEXT_Y + 7) return 0;
    int lx = cx - x0;
    if (lx < 0) return 0;
    int index = lx / 6;
    int col = lx % 6;
    if (index >= n || col >= 5) return 0;
    const unsigned char *g = oracle((unsigned char)s[index]);
    if (!g) return 0;
    return (g[cy - WARP_TEXT_Y] & (16 >> col)) != 0;
}

static int label_exact(const surface *s, const char *text, uint32_t color) {
    for (int y = 0; y < WARP_DESIGN_H; y++) {
        for (int x = 0; x < WARP_DESIGN_W; x++) {
            uint32_t p = at(s, x, y);
            int on = lit(text, x, y);
            if (on && p != color) return 0;
            if (!on && p == color) return 0;
        }
    }
    return 1;
}

static int palette_ok(const surface *s) {
    size_t n = (size_t)s->w * (size_t)s->h;
    for (size_t i = 0; i < n; i++)
        if (!known(s->px[i])) return 0;
    return 1;
}

static int covered(const surface *s) {
    size_t n = (size_t)s->w * (size_t)s->h;
    for (size_t i = 0; i < n; i++)
        if (s->px[i] == 0xffffffffu) return 0;
    return 1;
}

static int count_color(const surface *s, uint32_t color) {
    int n = 0;
    for (int y = 0; y < WARP_DESIGN_H; y++)
        for (int x = 0; x < WARP_DESIGN_W; x++)
            if (at(s, x, y) == color) n++;
    return n;
}

static int hot_block(const surface *s) {
    int minx = WARP_DESIGN_W, miny = WARP_DESIGN_H, maxx = -1, maxy = -1;
    for (int y = 0; y < WARP_DESIGN_H; y++) {
        for (int x = 0; x < WARP_DESIGN_W; x++) {
            if (at(s, x, y) != WARP_HOT) continue;
            if (x < minx) minx = x;
            if (y < miny) miny = y;
            if (x > maxx) maxx = x;
            if (y > maxy) maxy = y;
        }
    }
    if (maxx < 0) return 0;
    int w = maxx - minx + 1;
    int h = maxy - miny + 1;
    if (w < 8 || h < 4) return 0;
    if ((minx + maxx + 1) / 2 != WARP_MID_X) return 0;
    if ((miny + maxy + 1) / 2 != WARP_MID_Y) return 0;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++)
            if (at(s, x, y) != WARP_HOT) return 0;
    return at(s, WARP_MID_X, WARP_MID_Y) == WARP_HOT &&
           at(s, WARP_MID_X - 1, WARP_MID_Y - 1) == WARP_HOT;
}

static int row_impulse(const surface *s, int y) {
    for (int x = 0; x < WARP_BORE_W; x++) {
        uint32_t p = at(s, WARP_BORE_X + x, y);
        if (p == WARP_BODY || p == WARP_BRIGHT || p == WARP_DIM) return 1;
    }
    return 0;
}

static int bright_run(const surface *s, int y, int *start, int *len) {
    int b[WARP_BORE_W];
    int n = 0;
    for (int i = 0; i < WARP_BORE_W; i++) {
        uint32_t p = at(s, WARP_BORE_X + i, y);
        if (p != WARP_BODY && p != WARP_BRIGHT) return 0;
        b[i] = p == WARP_BRIGHT;
        n += b[i];
    }
    if (n < 1 || n >= WARP_BORE_W) return 0;
    int dark = 0;
    while (b[dark]) dark++;
    int runs = 0, runlen = 0, runstart = 0, counting = 0;
    for (int k = 0; k < WARP_BORE_W; k++) {
        int i = (dark + 1 + k) % WARP_BORE_W;
        if (b[i]) {
            if (!counting) {
                counting = 1;
                runs++;
                runlen = 0;
                runstart = i;
            }
            runlen++;
        } else {
            counting = 0;
        }
    }
    if (runs != 1) return 0;
    *start = runstart;
    *len = runlen;
    return 1;
}

typedef struct cluster {
    int y0, count;
    int start[WARP_BORE_H];
    int len[WARP_BORE_H];
} cluster;

static int collect(const surface *s, cluster *out, int maxn) {
    int n = 0;
    int y = WARP_BORE_Y;
    int y1 = WARP_BORE_Y + WARP_BORE_H;
    while (y < y1) {
        if (!row_impulse(s, y)) {
            y++;
            continue;
        }
        if (n >= maxn) return -1;
        cluster *cl = &out[n++];
        cl->y0 = y;
        cl->count = 0;
        while (y < y1 && row_impulse(s, y)) {
            if (!bright_run(s, y, &cl->start[cl->count], &cl->len[cl->count])) return -1;
            cl->count++;
            y++;
        }
    }
    return n;
}

static int helix(const cluster *cl, int direction) {
    if (cl->count < 8) return 0;
    int len = cl->len[0];
    if (len < 1 || len >= WARP_BORE_W) return 0;
    for (int i = 0; i < cl->count; i++) {
        if (cl->len[i] != len) return 0;
        if (i == 0) continue;
        int d = (cl->start[i] - cl->start[i - 1] + WARP_BORE_W) % WARP_BORE_W;
        int want = direction > 0 ? 1 : WARP_BORE_W - 1;
        if (d != want) return 0;
    }
    return 1;
}

static int mirror(const surface *s) {
    int y1 = WARP_HOUSING_Y + WARP_HOUSING_H;
    for (int y = WARP_HOUSING_Y; y < y1; y++) {
        for (int d = 0; d < WARP_MID_X; d++) {
            if (at(s, WARP_MID_X - 1 - d, y) != at(s, WARP_MID_X + d, y)) return 0;
        }
    }
    return 1;
}

static int same(const surface *a, const surface *b) {
    size_t n = (size_t)a->w * (size_t)a->h;
    return memcmp(a->px, b->px, n * sizeof(uint32_t)) == 0;
}

static void check_frame(surface *s, const char *name) {
    expect(s->outside == 0, name);
    expect(s->first_full, name);
    expect(s->calls >= 1 && s->calls < 8000, name);
    expect(covered(s), name);
    expect(palette_ok(s), name);
    if (s->native) {
        expect(s->unaligned == 0, name);
        expect(s->calls > 1, name);
    }
}

int main(void) {
    expect(oracle('P')[0] == 30, "font P");
    expect(oracle('A')[0] == 14, "font A");
    expect(oracle('W')[3] == 21, "font W");
    expect(oracle('G')[3] == 23, "font G");
    expect(oracle('N')[1] == 25, "font N");
    expect(oracle('R')[4] == 20, "font R");
    expect(oracle('C')[0] == 15, "font C");
    expect(oracle('E')[0] == 31, "font E");
    expect(oracle('I')[1] == 4, "font I");
    expect(oracle('L')[6] == 31, "font L");
    expect(oracle('O')[0] == 14, "font O");
    expect(oracle('U')[6] == 14, "font U");

    mark_calls = 0;
    warpcore_draw(0, 0, WARP_POWERING);
    warpcore_canvas dead = {0, 2560, 0, mark};
    warpcore_draw(&dead, 0, WARP_POWERING);
    dead.width = 1440;
    dead.height = -5;
    warpcore_draw(&dead, 0, WARP_POWERING);
    dead.height = 2560;
    dead.rect = 0;
    warpcore_draw(&dead, 0, WARP_POWERING);
    expect(mark_calls == 0, "null canvas draws nothing");

    int sizes[][2] = {
        {0, 100}, {-4, 2560}, {1440, 0}, {1, 1}, {179, 319},
        {180, 320}, {1439, 2560}, {1440, 2559}, {1441, 2561},
        {2560, 1440}, {8193, 100}
    };
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        surface s = {0};
        s.w = sizes[i][0];
        s.h = sizes[i][1];
        int live = s.w >= 1 && s.h >= 1 && s.w <= WARP_CANVAS_MAX && s.h <= WARP_CANVAS_MAX;
        if (live) {
            s.px = calloc((size_t)s.w * (size_t)s.h, sizeof(uint32_t));
            expect(s.px != 0, "alloc");
            if (!s.px) return 1;
        }
        render(&s, 1860, WARP_POWERING);
        if (!live) {
            expect(s.calls == 0, "rejected canvas");
        } else {
            check_frame(&s, "bounds");
            expect(s.px[0] == WARP_BLACK, "origin black");
            expect(s.px[(size_t)s.w * (size_t)s.h - 1] == WARP_BLACK ||
                       s.w * s.h == 1,
                   "far corner painted");
            free(s.px);
        }
    }

    surface edge = {0};
    edge.w = WARP_CANVAS_MAX;
    edge.h = WARP_CANVAS_MAX;
    warpcore_canvas edge_canvas = {edge.w, edge.h, &edge, bounds_only};
    warpcore_draw(&edge_canvas, WARP_SAMPLE_MEET_MS, WARP_POWERING);
    expect(edge.outside == 0, "8192 canvas stays inside");
    expect(edge.first_full, "8192 canvas is cleared");
    expect(edge.calls > 1 && edge.calls < 8000, "8192 canvas draws the core");

    surface a = {0}, b = {0};
    a.w = b.w = WARP_NATIVE_W;
    a.h = b.h = WARP_NATIVE_H;
    a.native = b.native = 1;
    a.px = calloc((size_t)a.w * (size_t)a.h, sizeof(uint32_t));
    b.px = calloc((size_t)b.w * (size_t)b.h, sizeof(uint32_t));
    expect(a.px && b.px, "native alloc");
    if (!a.px || !b.px) return 1;

    render(&a, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    check_frame(&a, "begin");
    render(&b, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    expect(same(&a, &b), "begin is deterministic");

    render(&a, 0, WARP_ONLINE);
    render(&a, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    render(&b, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    expect(same(&a, &b), "no retained state");

    uint64_t long_step = 2400ull * 4000000000ull;
    render(&a, WARP_SAMPLE_APPROACH_MS, WARP_POWERING);
    render(&b, (uint64_t)WARP_SAMPLE_APPROACH_MS + long_step, WARP_POWERING);
    expect(same(&a, &b), "long start stays on the loop");
    render(&b, (uint64_t)WARP_SAMPLE_APPROACH_MS + (uint64_t)WARP_PERIOD_MS * 50u, WARP_POWERING);
    expect(same(&a, &b), "fifty cycles match");
    render(&b, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    expect(!same(&a, &b), "approach differs from the start");

    render(&a, WARP_SAMPLE_MEET_MS, WARP_POWERING);
    render(&b, (uint64_t)WARP_SAMPLE_MEET_MS + (uint64_t)WARP_PERIOD_MS, WARP_POWERING);
    expect(same(&a, &b), "meet loops");
    render(&b, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    expect(!same(&a, &b), "meet differs from the start");
    render(&b, WARP_SAMPLE_APPROACH_MS, WARP_POWERING);
    expect(!same(&a, &b), "meet differs from the approach");

    render(&a, 0, WARP_ONLINE);
    render(&b, long_step + 1860ull, WARP_ONLINE);
    expect(same(&a, &b), "online ignores elapsed time");
    render(&b, 1, WARP_ONLINE);
    expect(same(&a, &b), "online at 1 ms matches 0 ms");
    render(&b, 0, WARP_POWERING);
    expect(!same(&a, &b), "online differs from powering at 0 ms");

    int foreign[] = {-3, -1, 2, 3, 100};
    for (unsigned i = 0; i < sizeof foreign / sizeof foreign[0]; i++) {
        render(&a, WARP_SAMPLE_APPROACH_MS, foreign[i]);
        render(&b, WARP_SAMPLE_APPROACH_MS, WARP_POWERING);
        expect(same(&a, &b), "unknown phase stays on powering");
        render(&b, WARP_SAMPLE_APPROACH_MS, WARP_ONLINE);
        expect(!same(&a, &b), "unknown phase is not online");
    }

    render(&a, WARP_GAP_START_MS, WARP_POWERING);
    render(&b, 0, WARP_POWERING);
    expect(!same(&a, &b), "the gap before the restart is its own frame");
    render(&a, 0, WARP_POWERING);
    render(&b, WARP_PERIOD_MS, WARP_POWERING);
    expect(same(&a, &b), "a full period matches the start");
    render(&b, (uint64_t)WARP_GAP_START_MS + 3ull * (uint64_t)WARP_PERIOD_MS, WARP_POWERING);
    render(&a, WARP_GAP_START_MS, WARP_POWERING);
    expect(same(&a, &b), "gap loops");

    render(&a, WARP_SAMPLE_BEGIN_MS, WARP_POWERING);
    expect(at(&a, WARP_HOUSING_X - 1, WARP_HOUSING_Y) == WARP_BLACK, "left of the core is black");
    expect(at(&a, WARP_HOUSING_X, WARP_HOUSING_Y) == WARP_RING, "top cap");
    expect(at(&a, WARP_HOUSING_X + WARP_HOUSING_W - 1, WARP_HOUSING_Y) == WARP_RING, "top cap reaches the right wall");
    expect(at(&a, WARP_HOUSING_X + WARP_HOUSING_W, WARP_HOUSING_Y) == WARP_BLACK, "right of the core is black");
    expect(at(&a, WARP_HOUSING_X, 61) == WARP_WALL, "outer wall");
    expect(at(&a, WARP_BORE_X - 1, 61) == WARP_EDGE, "inner bevel");
    expect(at(&a, WARP_MID_X, WARP_MID_Y) == WARP_BORE, "centre is dark at the start");
    expect(count_color(&a, WARP_HOT) == 0, "no flash at the start");
    expect(label_exact(&a, "POWERING UP WARPCORE", WARP_AMBER), "begin caption");
    expect(a.px[0] == WARP_BLACK && a.px[WARP_NATIVE_W - 1] == WARP_BLACK, "top edge");
    expect(a.px[(size_t)(WARP_NATIVE_H - 1) * WARP_NATIVE_W] == WARP_BLACK, "bottom edge");
    expect(a.px[(size_t)WARP_NATIVE_H * WARP_NATIVE_W - 1] == WARP_BLACK, "bottom-right pixel");

    cluster groups[4];
    int n = collect(&a, groups, 4);
    expect(n == 2, "two impulses at the start");
    expect(n == 2 && helix(&groups[0], 1) && helix(&groups[1], -1), "opposite helices at the start");
    expect(n == 2 && groups[0].y0 + groups[0].count - 1 < WARP_MID_Y, "top impulse starts above the centre");
    expect(n == 2 && groups[1].y0 > WARP_MID_Y, "bottom impulse starts below the centre");
    int begin_top = n == 2 ? groups[0].y0 : 0;
    int begin_bot = n == 2 ? groups[1].y0 + groups[1].count - 1 : 0;

    render(&a, WARP_SAMPLE_APPROACH_MS, WARP_POWERING);
    check_frame(&a, "approach");
    expect(at(&a, WARP_MID_X, WARP_MID_Y) == WARP_BORE, "centre stays dark while they approach");
    expect(count_color(&a, WARP_HOT) == 0, "no flash during the approach");
    expect(label_exact(&a, "POWERING UP WARPCORE", WARP_AMBER), "approach caption");
    n = collect(&a, groups, 4);
    expect(n == 2 && helix(&groups[0], 1) && helix(&groups[1], -1), "opposite helices while approaching");
    expect(n == 2 && groups[0].y0 > begin_top + 8, "top impulse has moved down");
    expect(n == 2 && groups[1].y0 + groups[1].count - 1 < begin_bot - 8, "bottom impulse has moved up");
    expect(n == 2 && groups[1].y0 - (groups[0].y0 + groups[0].count) >= 8, "they have not met yet");
    int approach_top = n == 2 ? groups[0].y0 : 0;

    render(&a, WARP_SAMPLE_MEET_MS, WARP_POWERING);
    check_frame(&a, "meet");
    expect(hot_block(&a), "the centre is one lit block when they meet");
    expect(label_exact(&a, "POWERING UP WARPCORE", WARP_AMBER), "meet caption");
    n = collect(&a, groups, 4);
    expect(n == 2 && helix(&groups[0], 1) && helix(&groups[1], -1), "opposite helices as they meet");
    expect(n == 2 && groups[0].y0 > approach_top, "top impulse is closer than during the approach");
    expect(n == 2 && groups[0].y0 < WARP_MID_Y && groups[1].y0 >= WARP_MID_Y, "impulses sit against the centre");

    render(&a, WARP_FADE_START_MS + 60, WARP_POWERING);
    check_frame(&a, "fade");
    expect(label_exact(&a, "POWERING UP WARPCORE", WARP_AMBER), "fade caption");

    render(&a, WARP_GAP_START_MS, WARP_POWERING);
    check_frame(&a, "gap");
    expect(count_color(&a, WARP_HOT) == 0, "the flash is gone before the restart");
    expect(collect(&a, groups, 4) == 0, "impulses are gone in the gap");
    expect(mirror(&a), "the idle core is symmetric");
    expect(label_exact(&a, "POWERING UP WARPCORE", WARP_AMBER), "gap caption");

    render(&a, 0, WARP_ONLINE);
    check_frame(&a, "online");
    expect(hot_block(&a), "online is lit at 0 ms");
    expect(collect(&a, groups, 4) == 0, "online has no travelling impulses");
    expect(mirror(&a), "the ready core is symmetric");
    expect(label_exact(&a, "WARPCORE ONLINE", WARP_BRIGHT), "online caption");
    expect(count_color(&a, WARP_AMBER) == 0, "online does not keep the powering caption");

    free(a.px);
    free(b.px);
    if (failures) {
        fprintf(stderr, "warpcore: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("warpcore: %d checks ok\n", checks);
    return 0;
}
