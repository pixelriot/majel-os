/* Host preview: four still PPMs and one looping GIF. Uses the renderer as-is. */
#include "warpcore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { GIF_COLORS = 16, GIF_FRAMES = 20, FRAME_MS = 120 };

static const uint32_t palette[GIF_COLORS] = {
    WARP_BLACK, WARP_BORE, WARP_WALL, WARP_EDGE, WARP_RING,
    WARP_DIM, WARP_BODY, WARP_AMBER, WARP_BRIGHT, WARP_HOT
};

static int index_of(uint32_t rgb) {
    switch (rgb) {
    case WARP_BLACK: return 0;
    case WARP_BORE: return 1;
    case WARP_WALL: return 2;
    case WARP_EDGE: return 3;
    case WARP_RING: return 4;
    case WARP_DIM: return 5;
    case WARP_BODY: return 6;
    case WARP_AMBER: return 7;
    case WARP_BRIGHT: return 8;
    case WARP_HOT: return 9;
    default: return -1;
    }
}

typedef struct surface {
    uint32_t *px;
    int w, h;
} surface;

static void paint(void *user, int x, int y, int w, int h, uint32_t rgb) {
    surface *s = user;
    for (int row = y; row < y + h; row++) {
        uint32_t *dst = s->px + (size_t)row * (size_t)s->w + (size_t)x;
        for (int col = 0; col < w; col++) dst[col] = rgb;
    }
}

static int render(surface *s, uint64_t elapsed, int phase) {
    warpcore_canvas c = {s->w, s->h, s, paint};
    warpcore_draw(&c, elapsed, phase);
    size_t n = (size_t)s->w * (size_t)s->h;
    for (size_t i = 0; i < n; i++) {
        if (index_of(s->px[i]) < 0) {
            fprintf(stderr, "preview: unexpected colour %06x\n", s->px[i]);
            return 0;
        }
    }
    return 1;
}

static int write_ppm(const char *path, const surface *s) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    if (fprintf(f, "P6\n%d %d\n255\n", s->w, s->h) < 0) {
        fclose(f);
        return 0;
    }
    size_t n = (size_t)s->w * (size_t)s->h;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = s->px[i];
        unsigned char rgb[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
        if (fwrite(rgb, 1, 3, f) != 3) {
            fclose(f);
            return 0;
        }
    }
    if (fclose(f) != 0) return 0;
    printf("%s\n", path);
    return 1;
}

typedef struct gif {
    FILE *fp;
    unsigned acc;
    int nbits;
    int code_size;
    int min_code_size;
    int next_code;
    unsigned char block[255];
    int block_len;
    int16_t dict[4096 * GIF_COLORS];
} gif;

static int block_byte(gif *g, unsigned char byte) {
    g->block[g->block_len++] = byte;
    if (g->block_len < 255) return 1;
    if (fputc(255, g->fp) == EOF) return 0;
    if (fwrite(g->block, 1, 255, g->fp) != 255) return 0;
    g->block_len = 0;
    return 1;
}

static int emit(gif *g, int code) {
    g->acc |= (unsigned)code << g->nbits;
    g->nbits += g->code_size;
    while (g->nbits >= 8) {
        if (!block_byte(g, (unsigned char)(g->acc & 255u))) return 0;
        g->acc >>= 8;
        g->nbits -= 8;
    }
    return 1;
}

static void gif_reset(gif *g) {
    g->code_size = g->min_code_size + 1;
    g->next_code = (1 << g->min_code_size) + 2;
    for (int i = 0; i < 4096 * GIF_COLORS; i++) g->dict[i] = -1;
}

static int gif_end_image(gif *g) {
    if (g->nbits > 0 && !block_byte(g, (unsigned char)(g->acc & 255u))) return 0;
    g->nbits = 0;
    g->acc = 0;
    if (g->block_len) {
        if (fputc(g->block_len, g->fp) == EOF) return 0;
        if (fwrite(g->block, 1, (size_t)g->block_len, g->fp) != (size_t)g->block_len) return 0;
        g->block_len = 0;
    }
    return fputc(0, g->fp) != EOF;
}

static int gif_frame(gif *g, const unsigned char *idx, size_t n) {
    gif_reset(g);
    int clear = 1 << g->min_code_size;
    int eoi = clear + 1;
    if (!emit(g, clear)) return 0;
    int prefix = idx[0];
    for (size_t i = 1; i < n; i++) {
        int pixel = idx[i];
        int slot = (prefix << 4) | pixel;
        if (g->dict[slot] >= 0) {
            prefix = g->dict[slot];
            continue;
        }
        if (!emit(g, prefix)) return 0;
        /* Grow after the emit. The code just added is written later, still
         * fitting the width a decoder is using for that value. */
        if (g->next_code == (1 << g->code_size) && g->code_size < 12)
            g->code_size++;
        if (g->next_code < 4096) {
            g->dict[slot] = (int16_t)g->next_code++;
        } else {
            if (!emit(g, clear)) return 0;
            gif_reset(g);
        }
        prefix = pixel;
    }
    if (!emit(g, prefix) || !emit(g, eoi)) return 0;
    return gif_end_image(g);
}

static int write_u16(FILE *f, int v) {
    unsigned char b[2] = {(unsigned char)v, (unsigned char)(v >> 8)};
    return fwrite(b, 1, 2, f) == 2;
}

static int write_gif(const char *path, surface *s, unsigned char *idx) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    gif g;
    memset(&g, 0, sizeof g);
    g.fp = f;
    g.min_code_size = 4;
    if (fwrite("GIF89a", 1, 6, f) != 6 || !write_u16(f, s->w) || !write_u16(f, s->h)) goto fail;
    if (fputc(0xF3, f) == EOF || fputc(0, f) == EOF || fputc(0, f) == EOF) goto fail;
    for (int i = 0; i < GIF_COLORS; i++) {
        uint32_t c = palette[i];
        unsigned char rgb[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
        if (fwrite(rgb, 1, 3, f) != 3) goto fail;
    }
    if (fwrite("\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 1, 19, f) != 19) goto fail;
    size_t n = (size_t)s->w * (size_t)s->h;
    for (int frame = 0; frame < GIF_FRAMES; frame++) {
        if (!render(s, (uint64_t)frame * FRAME_MS, WARP_POWERING)) goto fail;
        for (size_t i = 0; i < n; i++) idx[i] = (unsigned char)index_of(s->px[i]);
        unsigned char gce[8] = {0x21, 0xf9, 0x04, 0x04, FRAME_MS / 10, 0, 0, 0};
        if (fwrite(gce, 1, 8, f) != 8) goto fail;
        if (fputc(0x2c, f) == EOF || !write_u16(f, 0) || !write_u16(f, 0)) goto fail;
        if (!write_u16(f, s->w) || !write_u16(f, s->h) || fputc(0, f) == EOF) goto fail;
        if (fputc(g.min_code_size, f) == EOF) goto fail;
        if (!gif_frame(&g, idx, n)) goto fail;
    }
    if (fputc(0x3b, f) == EOF) goto fail;
    if (fclose(f) != 0) return 0;
    printf("%s\n", path);
    return 1;
fail:
    fclose(f);
    return 0;
}

static int join_path(char *out, size_t n, const char *dir, const char *name) {
    int wrote = snprintf(out, n, "%s/%s", dir, name);
    return wrote > 0 && (size_t)wrote < n;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: preview <outdir>\n");
        return 2;
    }
    surface s = {0};
    s.w = WARP_NATIVE_W;
    s.h = WARP_NATIVE_H;
    size_t n = (size_t)s.w * (size_t)s.h;
    s.px = calloc(n, sizeof(uint32_t));
    unsigned char *idx = calloc(n, 1);
    if (!s.px || !idx) return 1;

    struct {
        const char *name;
        int phase;
        uint64_t ms;
    } stills[] = {
        {"begin.ppm", WARP_POWERING, WARP_SAMPLE_BEGIN_MS},
        {"approach.ppm", WARP_POWERING, WARP_SAMPLE_APPROACH_MS},
        {"meet.ppm", WARP_POWERING, WARP_SAMPLE_MEET_MS},
        {"online.ppm", WARP_ONLINE, 0}
    };
    char path[512];
    for (unsigned i = 0; i < sizeof stills / sizeof stills[0]; i++) {
        if (!join_path(path, sizeof path, argv[1], stills[i].name)) return 1;
        if (!render(&s, stills[i].ms, stills[i].phase) || !write_ppm(path, &s)) {
            fprintf(stderr, "preview: %s failed\n", stills[i].name);
            return 1;
        }
    }
    if (!join_path(path, sizeof path, argv[1], "powering.gif")) return 1;
    if (!write_gif(path, &s, idx)) {
        fprintf(stderr, "preview: powering.gif failed\n");
        return 1;
    }
    free(s.px);
    free(idx);
    return 0;
}
