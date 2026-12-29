// Bayer raw (SBGGR8/10/12/16, as fimc-is-video.c sizes them) to a gray image
// of at most 640x480, then quirc, then wifi_qr_parse().
//
// Samsung's SBGGR10 is packed 4 pixels in 5 bytes, SBGGR12 is 2 pixels in
// 3 bytes. SBGGR8 is one byte, SBGGR16 is little-endian 16-bit. The spare
// plane is not part of this buffer.
//
// Memory, all released before return except the caller's ssid/pass:
//   one struct quirc (malloc in quirc_new / quirc_resize)
//   gray image w*h, w <= 640 and h <= 480, so at most 307200 bytes
//   quirc aliases the pixel buffer to that image (QUIRC_PIXEL_ALIAS_IMAGE)
//   flood-fill scratch (h * 2 / 3) * 16 bytes (four ints); 480 rows -> 5120
// Static, not counted in that malloc: quirc_code, quirc_data, text[513].
// qr_frame_read is not reentrant.
// Host x86_64 sizes from tests/qr_frame.c: struct quirc 15640, quirc_code
// 3956, quirc_data 8920. Peak malloc is at most 15640 + 307200 + 5120
// = 327960 bytes.
// Nothing here is printed, and the payload buffer is wiped before return.

#include "quirc_internal.h"
#include "wifi_qr.h"

static const unsigned QR_SBGGR8 = 0x31384142u;
static const unsigned QR_SBGGR10 = 0x30314742u;
static const unsigned QR_SBGGR12 = 0x32314742u;
static const unsigned QR_SBGGR16 = 0x32525942u;

/* What the last picture held: finder patterns (a code has three) and whole codes. */
static int qr_corners, qr_codes;

static void qr_frame_wipe(void *p, int n) {
    volatile unsigned char *d = (volatile unsigned char *)p;
    while (n-- > 0)
        *d++ = 0;
}

static int qr_align16(int n) {
    return (n + 15) & ~15;
}

static int qr_stride(unsigned fourcc, int width, int bytes_per_line) {
    if (bytes_per_line > 0)
        return bytes_per_line;
    if (fourcc == QR_SBGGR8)
        return width;
    if (fourcc == QR_SBGGR16)
        return width * 2;
    if (fourcc == QR_SBGGR10)
        return qr_align16((width * 5) >> 2);
    if (fourcc == QR_SBGGR12)
        return qr_align16((width * 3) >> 1);
    return 0;
}

/* One sample as 0..255, or -1 if the pixel is outside the buffer. */
static int qr_sample(unsigned fourcc, int width, int stride,
                     const unsigned char *data, int data_len, int x, int y) {
    if (x < 0 || y < 0 || x >= width)
        return -1;
    if (fourcc == QR_SBGGR8) {
        int o = y * stride + x;
        if (o < 0 || o >= data_len)
            return -1;
        return data[o];
    }
    if (fourcc == QR_SBGGR16) {
        int o = y * stride + x * 2;
        if (o < 0 || o + 1 >= data_len)
            return -1;
        return data[o + 1];
    }
    if (fourcc == QR_SBGGR10) {
        int o = y * stride + (x >> 2) * 5;
        int p = x & 3;
        if (o < 0 || o + 4 >= data_len)
            return -1;
        return (data[o + p] << 2 | ((data[o + 4] >> (p * 2)) & 3)) >> 2;
    }
    if (fourcc == QR_SBGGR12) {
        int o = y * stride + (x >> 1) * 3;
        int p = x & 1;
        if (o < 0 || o + 2 >= data_len)
            return -1;
        return (data[o + p] << 4 | ((data[o + 2] >> (p * 4)) & 15)) >> 4;
    }
    return -1;
}

/* NULL: a Wi-Fi QR was written into ssid and pass.
   Otherwise a fixed literal, and both buffers are cleared. */
static const char *qr_frame_read(unsigned fourcc, int width, int height,
                                 int bytes_per_line, const unsigned char *data,
                                 int data_len, char *ssid, int ssid_n,
                                 char *pass, int pass_n) {
    static struct quirc_code code;
    static struct quirc_data decoded;
    static char text[513];
    int stride, scale, ow, oh, y, x, i, ncodes, got;
    const char *why = "NO QR CODE";
    struct quirc *q;
    unsigned char *gray;

    if (ssid && ssid_n > 0)
        qr_frame_wipe(ssid, ssid_n);
    if (pass && pass_n > 0)
        qr_frame_wipe(pass, pass_n);
    if (!data || width < 1 || height < 1 || width > 8192 || height > 8192)
        return "BAD FRAME";
    if (fourcc != QR_SBGGR8 && fourcc != QR_SBGGR10 && fourcc != QR_SBGGR12 &&
        fourcc != QR_SBGGR16)
        return "BAD FRAME";
    stride = qr_stride(fourcc, width, bytes_per_line);
    if (stride < 1 || height > data_len / stride)
        return "BAD FRAME";

    scale = 1;
    if (width > 640)
        scale = (width + 639) / 640;
    if (height > 480) {
        int sy = (height + 479) / 480;
        if (sy > scale)
            scale = sy;
    }
    ow = width / scale;
    oh = height / scale;
    if (ow < 1)
        ow = 1;
    if (oh < 1)
        oh = 1;
    if (ow > 640)
        ow = 640;
    if (oh > 480)
        oh = 480;

    q = quirc_new();
    if (!q)
        return "QR DECODER FULL";
    if (quirc_resize(q, ow, oh) < 0) {
        quirc_destroy(q);
        return "QR DECODER FULL";
    }
    gray = quirc_begin(q, 0, 0);
    for (y = 0; y < oh; y++) {
        int y0 = y * scale;
        int y1 = y0 + scale;
        if (y1 > height)
            y1 = height;
        for (x = 0; x < ow; x++) {
            int x0 = x * scale;
            int x1 = x0 + scale;
            int sum = 0, count = 0, yy, xx;
            if (x1 > width)
                x1 = width;
            for (yy = y0; yy < y1; yy++) {
                for (xx = x0; xx < x1; xx++) {
                    int s = qr_sample(fourcc, width, stride, data, data_len, xx, yy);
                    if (s >= 0) {
                        sum += s;
                        count++;
                    }
                }
            }
            gray[y * ow + x] = count ? (unsigned char)(sum / count) : 255;
        }
    }
    quirc_end(q);

    got = 0;
    ncodes = quirc_count(q);
    qr_corners = q->num_capstones;
    qr_codes = ncodes;
    for (i = 0; i < ncodes; i++) {
        int n;
        quirc_extract(q, i, &code);
        if (quirc_decode(&code, &decoded) != QUIRC_SUCCESS) {
            /* A front camera may deliver a mirrored picture. */
            quirc_flip(&code);
            if (quirc_decode(&code, &decoded) != QUIRC_SUCCESS)
                continue;
        }
        n = decoded.payload_len;
        if (n < 0)
            n = 0;
        if (n > 512)
            n = 512;
        for (x = 0; x < n; x++)
            text[x] = (char)decoded.payload[x];
        text[n] = 0;
        why = wifi_qr_parse(text, ssid, ssid_n, pass, pass_n);
        got = 1;
        if (!why)
            break;
    }
    quirc_destroy(q);
    qr_frame_wipe(text, (int)sizeof text);
    qr_frame_wipe(&code, (int)sizeof code);
    qr_frame_wipe(&decoded, (int)sizeof decoded);
    if (!got)
        return "NO QR CODE";
    return why;
}

/* The front camera of the S7 Edge, measured on 23.12.2026: 1304x980, 12 bits per
   pixel as a little-endian bit stream, 1968 bytes per line, and only the low 10
   bits are used. Without exposure control the picture is dark. So: add up 2x2
   pixels, take the middle 640x480, and stretch what is there to 0..255. With
   mode 1 every pixel is compared with its surroundings instead, for uneven light.
   Mode 2 takes the middle at full resolution, for a code that is small or far away.
   The rear camera delivers the same format as 2016x1512. There modes 0 and 1 look at
   every third pair of pixels, so at nearly all of the picture, and mode 3 at every
   second one. A sample is always 2x2 pixels: one of each colour, or edges would shimmer. */
static int s7_w = 1304, s7_h = 980, s7_stride = 1968, s7_step = 2;
enum { QR_W = 640, QR_H = 480 };
struct s7_picture {
    unsigned short sum[QR_H][QR_W];
    unsigned area[QR_H + 1][QR_W + 1];
    unsigned count[4096];
    unsigned char gray[QR_H * QR_W];
    int dark, middle, bright; /* 1, 50 and 99 of 100 pixels, per pixel, 10 bits */
};
static int s7_pixel(const unsigned char *raw, int x, int y) {
    const unsigned char *p = raw + y * s7_stride + (x >> 1) * 3;
    return x & 1 ? p[1] >> 4 | p[2] << 4 : p[0] | (p[1] & 15) << 8;
}
static void s7_prepare(struct s7_picture *s, const unsigned char *raw, int mode) {
    unsigned seen = 0, all = QR_W * QR_H;
    int x, y, low, span, step = mode == 2 ? 1 : mode == 3 ? 2 : s7_step;
    int left = (s7_w - QR_W * step) / 2 & ~1, top = (s7_h - QR_H * step) / 2 & ~1;
    for (x = 0; x < 4096; x++)
        s->count[x] = 0;
    for (y = 0; y < QR_H; y++)
        for (x = 0; x < QR_W; x++) {
            int rx = left + x * step, ry = top + y * step;
            int v = s7_pixel(raw, rx, ry) + s7_pixel(raw, rx + 1, ry) +
                    s7_pixel(raw, rx, ry + 1) + s7_pixel(raw, rx + 1, ry + 1);
            s->sum[y][x] = (unsigned short)v;
            s->count[v > 4095 ? 4095 : v]++;
        }
    s->dark = s->middle = s->bright = 0;
    for (x = 0; x < 4096; x++) {
        unsigned before = seen;
        seen += s->count[x];
        if (before <= all / 100 && seen > all / 100)
            s->dark = x;
        if (before <= all / 2 && seen > all / 2)
            s->middle = x;
        if (before <= all - all / 100 && seen > all - all / 100)
            s->bright = x;
    }
    low = s->dark;
    span = s->bright > low ? s->bright - low : 1;
    if (mode == 1)
        for (y = 0; y < QR_H; y++) {
            unsigned line = 0;
            for (x = 0; x < QR_W; x++) {
                line += s->sum[y][x];
                s->area[y + 1][x + 1] = s->area[y][x + 1] + line;
            }
        }
    for (y = 0; y < QR_H; y++)
        for (x = 0; x < QR_W; x++) {
            int v = s->sum[y][x], g;
            if (mode == 1) {
                int l = x < 40 ? 0 : x - 40, r = x > QR_W - 41 ? QR_W : x + 41;
                int t = y < 40 ? 0 : y - 40, b = y > QR_H - 41 ? QR_H : y + 41;
                unsigned mean = (s->area[b][r] - s->area[t][r] - s->area[b][l] + s->area[t][l]) /
                                (unsigned)((r - l) * (b - t));
                g = 128 + (v - (int)mean) * 255 / span;
            } else {
                g = (v - low) * 255 / span;
            }
            s->gray[y * QR_W + x] = (unsigned char)(g < 0 ? 0 : g > 255 ? 255 : g);
        }
    s->dark /= 4;
    s->middle /= 4;
    s->bright /= 4;
}
