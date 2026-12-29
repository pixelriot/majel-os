/* Host-side check of qr_frame_read. Invented SSIDs only. The passphrase is
   compared and then wiped; it is not written to stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "../boot/qr_frame.h"
#include "quirc_internal.h"

static void wipe(void *p, size_t n) {
    volatile unsigned char *d = p;
    while (n--)
        *d++ = 0;
}

static int read_all(const char *path, unsigned char **out, size_t *out_n) {
    FILE *f = fopen(path, "rb");
    long n;
    unsigned char *buf;
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    n = ftell(f);
    if (n < 0 || n > 32 * 1024 * 1024) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = malloc((size_t)n);
    if (!buf) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    *out = buf;
    *out_n = (size_t)n;
    return 0;
}

int main(int argc, char **argv) {
    struct {
        char magic[4];
        uint32_t fourcc, width, height, stride, kind;
        char ssid[33];
        char pass[64];
    } __attribute__((packed)) hdr;
    unsigned char *file = 0;
    size_t file_n = 0, raw_n, need;
    const unsigned char *raw;
    char ssid[33], pass[64], expect_ssid[33], expect_pass[64];
    const char *why;
    int ssid_ok = 0, pass_ok = 0, literal_ok = 0;
    const char *name;

    printf("mem quirc_obj %zu image_max %d flood_max %zu code %zu data %zu\n",
           sizeof(struct quirc), 640 * 480,
           (size_t)(480 * 2 / 3) * sizeof(struct quirc_flood_fill_vars),
           sizeof(struct quirc_code), sizeof(struct quirc_data));
    if (argc != 3) {
        fprintf(stderr, "usage: qr-frame-test file.qrf name\n");
        return 2;
    }
    name = argv[2];
    if (read_all(argv[1], &file, &file_n) != 0) {
        fprintf(stderr, "read fail\n");
        return 2;
    }
    if (file_n < sizeof hdr) {
        fprintf(stderr, "short\n");
        free(file);
        return 2;
    }
    memcpy(&hdr, file, sizeof hdr);
    if (memcmp(hdr.magic, "QRF1", 4) != 0 || hdr.width == 0 || hdr.height == 0 ||
        hdr.stride == 0 || hdr.height > (UINT32_MAX / hdr.stride)) {
        fprintf(stderr, "bad header\n");
        free(file);
        return 2;
    }
    raw_n = (size_t)hdr.stride * hdr.height;
    need = sizeof hdr + raw_n;
    if (file_n < need) {
        fprintf(stderr, "truncated\n");
        free(file);
        return 2;
    }
    raw = file + sizeof hdr;
    memcpy(expect_ssid, hdr.ssid, 33);
    memcpy(expect_pass, hdr.pass, 64);
    expect_ssid[32] = 0;
    expect_pass[63] = 0;
    memset(ssid, 0, sizeof ssid);
    memset(pass, 0, sizeof pass);
    why = qr_frame_read(hdr.fourcc, (int)hdr.width, (int)hdr.height, (int)hdr.stride,
                        raw, (int)raw_n, ssid, (int)sizeof ssid, pass, (int)sizeof pass);
    printf("case %s\n", name);
    printf("literal %s\n", why ? why : "OK");
    if (hdr.kind == 1) {
        ssid_ok = why == 0 && strcmp(ssid, expect_ssid) == 0;
        pass_ok = why == 0 && strcmp(pass, expect_pass) == 0;
        literal_ok = ssid_ok && pass_ok;
    } else if (hdr.kind == 2) {
        literal_ok = why && strcmp(why, "NO QR CODE") == 0;
        ssid_ok = ssid[0] == 0;
        pass_ok = pass[0] == 0;
    } else if (hdr.kind == 3) {
        literal_ok = why && strcmp(why, "NOT A WI-FI CODE") == 0;
        ssid_ok = ssid[0] == 0;
        pass_ok = pass[0] == 0;
    }
    printf("ssid_ok %d\n", ssid_ok);
    printf("pass_ok %d\n", pass_ok);
    wipe(pass, sizeof pass);
    wipe(expect_pass, sizeof expect_pass);
    wipe(hdr.pass, sizeof hdr.pass);
    wipe(file, file_n);
    free(file);
    return literal_ok && ssid_ok && pass_ok ? 0 : 1;
}
