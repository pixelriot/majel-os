// Second camera probe for the hero2lte sensor node. Recovery only, not a boot image.
// Stages: 1 open + S_INPUT NORMAL, 2 + S_FMT, 3 + one MMAP buffer, never mapped, then free it.
// 4 pick the firmware name, 5 + power up and load it, 6 + firmware answers (rejects 3AA alone),
// 7 chain 3AA > ISP instead, 8 chain 3AA > ISP > scaler. Stages 4-8 run in a private mount namespace: SYSTEM read-only, /data an empty tmpfs.
// 9 stage 8 + image memory queued and freed, 10 + firmware sets the sensor mode, 11 + stream,
// brightness and QR result.
// The rear camera needs its companion chip first (video109): stage 4 rear only loads that.
// A line is written before every device call except inside the frame loop. Images stay in RAM,
// no pixel bytes and no QR content are printed.
#include "qr_frame.h"
#ifdef PROBE_TEST
#define ROOT "/fake"
#else
#define ROOT ""
#endif
typedef unsigned int u32;
typedef unsigned char u8;
typedef unsigned short u16;
typedef int s32;

static long call(long n, long a, long b, long c, long d, long e, long f) {
    register long x0 asm("x0") = a, x1 asm("x1") = b, x2 asm("x2") = c;
    register long x3 asm("x3") = d, x4 asm("x4") = e, x5 asm("x5") = f, x8 asm("x8") = n;
    asm volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
    return x0;
}
#define sys(n, a, b, c) call(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)

static void memzero(void *p, int n) {
    volatile u8 *d = p;
    while (n-- > 0)
        *d++ = 0;
}
static int slen(const char *s) {
    int n = 0;
    while (s[n])
        n++;
    return n;
}
#ifdef LAB_CAMERA
/* /sbin/lab-camera, started by the service (boot/lab_camera.h). Output is a pipe with
   records: V and a picture, N or E and 32 bytes of text, Q with name and password.
   The report of the probe goes to the kernel log, it never holds what a code says. */
enum { VIEW_X = 120, VIEW_Y = 160 };
static u8 record[1 + VIEW_X * VIEW_Y];
static int record_left, record_size;
static char fail_text[33];
static volatile int stop_asked;
static void log_text(const char *s, int n) {
    static char line[200] = "majel-camera: ";
    static int used = 14;
    static int fd = -2;
    if (fd == -2)
        fd = (int)sys(56, -100, "/dev/kmsg", 1);
    for (int i = 0; i < n; i++) {
        if (s[i] != '\n' && used < 199)
            line[used++] = s[i];
        if (s[i] == '\n') {
            sys(64, fd, line, used);
            used = 14;
        }
    }
}
static void wr(const char *s) {
    log_text(s, slen(s));
}
#else
static void log_text(const char *s, int n) {
    sys(64, 1, s, n);
}
static void wr(const char *s) {
    sys(64, 1, s, slen(s));
}
#endif
static void wl(const char *s) {
    wr(s);
    wr("\n");
}
static int printable(unsigned c) {
    return c >= 32 && c < 127;
}
static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}
static int eq(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}
static int contains(const char *s, int n, const char *lit) {
    int m = slen(lit);
    for (int i = 0; i + m <= n; i++) {
        int j = 0;
        while (j < m && s[i + j] == lit[j])
            j++;
        if (j == m)
            return 1;
    }
    return 0;
}

struct out {
    char d[180];
    int n;
};
static void oadd(struct out *o, const char *s) {
    while (*s && o->n < 178)
        o->d[o->n++] = *s++;
}
static void onum(struct out *o, unsigned v) {
    char t[10];
    int i = 10;
    do
        t[--i] = (char)('0' + v % 10);
    while (v /= 10);
    while (i < 10 && o->n < 178)
        o->d[o->n++] = t[i++];
}
static void oflush(struct out *o) {
    if (o->n < 179)
        o->d[o->n++] = '\n';
    log_text(o->d, o->n);
    o->n = 0;
}
static void errno_line(const char *what, long rc) {
    struct out o;
    o.n = 0;
    oadd(&o, what);
    oadd(&o, " errno ");
    onum(&o, (unsigned)(-rc));
#ifdef LAB_CAMERA
    /* The first failure is the cause, the later ones follow from it. */
    int at = 0;
    for (int i = 0; i < o.n; i++)
        if (o.d[i] == '/')
            at = i + 1; /* a file without its folder */
    for (int i = 0, first = !fail_text[0]; first && i < 31 && at < o.n; i++, at++)
        fail_text[i] = o.d[at] >= 'a' && o.d[at] <= 'z' ? (char)(o.d[at] - 32) : o.d[at] == '_' ? ' ' : o.d[at];
#endif
    oflush(&o);
}

static void fw_close(void);
static void fw_restore(void);
static void kernel_log(void);
static void on_alarm(int sig) {
    (void)sig;
    wl("timeout");
    fw_close();
    fw_restore();
    kernel_log();
    call(94, 2, 0, 0, 0, 0, 0);
}

struct ksa {
    void (*handler)(int);
    unsigned long flags;
    void (*restorer)(void);
    unsigned long mask;
};
struct itv {
    long isec, iusec, vsec, vusec;
};
static void alarm_arm(int seconds) {
    struct ksa sa;
    struct itv it;
    long rc;
    memzero(&sa, (int)sizeof sa);
    sa.handler = on_alarm;
    wl("rt_sigaction SIGALRM");
    rc = call(134, 14, (long)&sa, 0, 8, 0, 0);
    if (rc < 0)
        errno_line("rt_sigaction", rc);
    memzero(&it, (int)sizeof it);
    it.vsec = seconds;
    wl("setitimer");
    rc = call(103, 0, (long)&it, 0, 0, 0, 0);
    if (rc < 0)
        errno_line("setitimer", rc);
}
/* A pulled cable must not end the process while the sensor streams. */
#ifdef LAB_CAMERA
/* Once is enough. Another signal could interrupt a driver call of the way out. */
static void term_ignore(void) {
    struct ksa sa;
    memzero(&sa, (int)sizeof sa);
    sa.handler = (void (*)(int))1;
    call(134, 15, (long)&sa, 0, 8, 0, 0);
}
static void on_term(int sig) {
    (void)sig;
    stop_asked = 1;
    term_ignore();
}
#endif
static void signals_ignore(void) {
    static const int list[] = {1, 2, 13, 15};
    struct ksa sa;
    memzero(&sa, (int)sizeof sa);
    sa.handler = (void (*)(int))1;
    for (int i = 0; i < 4; i++)
        call(134, list[i], (long)&sa, 0, 8, 0, 0);
#ifdef LAB_CAMERA
    /* The service asks, it never kills: the sensor has to stop first. */
    sa.handler = on_term;
    call(134, 15, (long)&sa, 0, 8, 0, 0);
#endif
}
static void alarm_off(void) {
    struct itv it;
    long rc;
    memzero(&it, (int)sizeof it);
    wl("setitimer 0");
    rc = call(103, 0, (long)&it, 0, 0, 0, 0);
    if (rc < 0)
        errno_line("setitimer", rc);
}

/* Linux 3.18 uapi, aarch64. Sizes are in the ioctl number. */
struct v4l2_capability {
    u8 driver[16], card[32], bus_info[32];
    u32 version, capabilities, device_caps, reserved[3];
};
struct v4l2_pix_format {
    u32 width, height, pixelformat, field, bytesperline, sizeimage, colorspace, priv, flags;
};
struct v4l2_plane_pix_format {
    u32 sizeimage;
    u16 bytesperline, reserved[7];
} __attribute__((packed));
struct v4l2_pix_format_mplane {
    u32 width, height, pixelformat, field, colorspace;
    struct v4l2_plane_pix_format plane_fmt[8];
    u8 num_planes, flags, reserved[10];
} __attribute__((packed));
struct v4l2_rect {
    s32 left, top;
    u32 width, height;
};
struct v4l2_clip {
    struct v4l2_rect c;
    struct v4l2_clip *next;
};
struct v4l2_window {
    struct v4l2_rect w;
    u32 field, chromakey;
    struct v4l2_clip *clips;
    u32 clipcount;
    void *bitmap;
    u8 global_alpha;
};
struct v4l2_format {
    u32 type;
    union {
        struct v4l2_pix_format pix;
        struct v4l2_pix_format_mplane pix_mp;
        struct v4l2_window win;
        u8 raw_data[200];
    } fmt;
};
struct v4l2_requestbuffers {
    u32 count, type, memory, reserved[2];
};
struct v4l2_timeval {
    long sec, usec;
};
struct v4l2_timecode {
    u32 type, flags;
    u8 frames, seconds, minutes, hours, userbits[4];
};
struct v4l2_plane {
    u32 bytesused, length;
    union {
        u32 mem_offset;
        unsigned long userptr;
        s32 fd;
    } m;
    u32 data_offset, reserved[11];
};
struct v4l2_buffer {
    u32 index, type, bytesused, flags, field;
    struct v4l2_timeval timestamp;
    struct v4l2_timecode timecode;
    u32 sequence, memory;
    union {
        u32 offset;
        unsigned long userptr;
        struct v4l2_plane *planes;
        s32 fd;
    } m;
    u32 length, reserved2, reserved;
};
_Static_assert(sizeof(struct v4l2_capability) == 104, "capability");
_Static_assert(sizeof(struct v4l2_requestbuffers) == 20, "reqbufs");
_Static_assert(sizeof(struct v4l2_plane) == 64, "plane");
_Static_assert(sizeof(struct v4l2_buffer) == 88, "buffer");
_Static_assert(sizeof(struct v4l2_format) == 208, "format");
_Static_assert(__builtin_offsetof(struct v4l2_format, fmt.pix_mp.num_planes) == 188, "mplane");
_Static_assert(sizeof(struct ksa) == 32, "sigaction");

#define IOC(dir, nr, size) ((u32)(((dir) << 30) | ((size) << 16) | ((u32)'V' << 8) | (nr)))
#define VIDIOC_S_FMT IOC(3, 5, 208)
#define VIDIOC_REQBUFS IOC(3, 8, 20)
#define VIDIOC_QUERYBUF IOC(3, 9, 88)
#define VIDIOC_S_INPUT IOC(3, 39, 4)
enum { MPLANE = 9, MMAP = 1, SBGGR10 = 0x30314742u };

static int read_text(const char *path, char *out, int cap) {
    int fd = (int)sys(56, -100, path, 0);
    long n;
    if (fd < 0)
        return fd;
    n = sys(63, fd, out, cap - 1);
    sys(57, fd, 0, 0);
    if (n < 0)
        return (int)n;
    if (n > cap - 1)
        n = cap - 1;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r'))
        n--;
    out[n] = 0;
    for (int i = 0; i < (int)n; i++)
        if (!printable((unsigned char)out[i]))
            out[i] = '.';
    return (int)n;
}
static void put_dec(char *d, int *i, int n) {
    if (n >= 100)
        d[(*i)++] = (char)('0' + n / 100);
    if (n >= 10)
        d[(*i)++] = (char)('0' + (n / 10) % 10);
    d[(*i)++] = (char)('0' + n % 10);
}
static void dev_path(char *d, int n) {
    int i = 0;
    const char *p = "/dev/video";
    while (*p)
        d[i++] = *p++;
    put_dec(d, &i, n);
    d[i] = 0;
}
static int sysfs_name(const char *kind, int n, char *out, int cap) {
    char path[96];
    int i = 0;
    const char *p = ROOT "/sys/class/video4linux/";
    while (*p)
        path[i++] = *p++;
    while (*kind)
        path[i++] = *kind++;
    put_dec(path, &i, n);
    p = "/name";
    while (*p)
        path[i++] = *p++;
    path[i] = 0;
    return read_text(path, out, cap);
}
static int parse_subdev(const char *name) {
    const char *p = "sensor-subdev.";
    int n = 0, digits = 0;
    while (*p) {
        if (*p++ != *name++)
            return -1;
    }
    if (!*name)
        return -1;
    while (*name) {
        if (*name < '0' || *name > '9' || digits > 6)
            return -1;
        n = n * 10 + (*name - '0');
        name++;
        digits++;
    }
    return n;
}

static int sub_ids[16];
static int sub_n;
static int node_ss0 = -1, node_ss1 = -1, node_30s = -1;
/* The chain behind 30s. The driver looks the links up by number, so a node
   with the right name but another number is refused. */
enum { N30P, NI0S, NI0P, NM0S, NM0P, CHAIN };
static const struct {
    const char *name;
    int node;
} chain_node[CHAIN] = {{"exynos-fimc-is-30p", 112}, {"exynos-fimc-is-i0s", 130},
                       {"exynos-fimc-is-i0p", 132}, {"exynos-fimc-is-m0s", 160},
                       {"exynos-fimc-is-m0p", 170}};
static void remember_sub(int id) {
    struct out o;
    if (id < 0)
        return;
    for (int i = 0; i < sub_n; i++)
        if (sub_ids[i] == id)
            return;
    if (sub_n < 16)
        sub_ids[sub_n++] = id;
    o.n = 0;
    oadd(&o, "subdev ");
    onum(&o, (unsigned)id);
    oflush(&o);
}
static int has_id(int id) {
    for (int i = 0; i < sub_n; i++)
        if (sub_ids[i] == id)
            return 1;
    return 0;
}
static void scan_sysfs(void) {
    char name[80];
    wl("scan sysfs");
    for (int n = 0; n < 64; n++) {
        if (sysfs_name("v4l-subdev", n, name, (int)sizeof name) > 0)
            remember_sub(parse_subdev(name));
    }
    for (int n = 0; n < 256; n++) {
        struct out o;
        if (sysfs_name("video", n, name, (int)sizeof name) <= 0)
            continue;
        if (eq(name, "exynos-fimc-is-ss0"))
            node_ss0 = n;
        else if (eq(name, "exynos-fimc-is-ss1"))
            node_ss1 = n;
        else if (eq(name, "exynos-fimc-is-30s"))
            node_30s = n;
        else
            continue;
        o.n = 0;
        oadd(&o, "node ");
        onum(&o, (unsigned)n);
        oadd(&o, " ");
        oadd(&o, name);
        oflush(&o);
    }
}

enum { KEEP = 600 };
static char kept[KEEP][181];
static int kept_n, kept_i;
static int interesting(const char *s, int n) {
    static const char *const key[] = {"camera", "fimc", "csis", "imx", "s5k", "companion",
                                       "ois", "v4l2", "mipi", "gpio", "ion", "[@]", "firmware", 0};
    char low[180];
    int m = n < 179 ? n : 179;
    for (int i = 0; i < m; i++)
        low[i] = lower(s[i]);
    if (contains(low, m, "password") || contains(low, m, "psk=") || contains(low, m, "ssid=") ||
        contains(low, m, "mctl[") || contains(low, m, "pin_ctrl"))
        return 0;
    for (int k = 0; key[k]; k++)
        if (contains(low, m, key[k]))
            return 1;
    return 0;
}
static void keep_line(const char *s, int n) {
    int m = n < 180 ? n : 180;
    if (kept_n < KEEP)
        kept_n++;
    for (int i = 0; i < m; i++)
        kept[kept_i][i] = printable((unsigned char)s[i]) ? s[i] : '.';
    kept[kept_i][m] = 0;
    kept_i = (kept_i + 1) % KEEP;
}
static void scan_lines(const char *s, int n) {
    int start = 0;
    for (int i = 0; i <= n; i++)
        if (i == n || s[i] == '\n') {
            int len = i - start;
            while (len && (s[start + len - 1] == '\r' || s[start + len - 1] == '\n'))
                len--;
            if (len > 0 && interesting(s + start, len))
                keep_line(s + start, len);
            start = i + 1;
        }
}
static void kernel_log(void) {
#ifndef LAB_CAMERA
    static char buf[65536];
    int fd;
    wl("open /dev/kmsg");
    fd = (int)sys(56, -100, "/dev/kmsg", 04000);
    if (fd < 0) {
        errno_line("kmsg", fd);
        return;
    }
    for (int i = 0; i < 8000; i++) {
        long n = sys(63, fd, buf, (long)(sizeof buf - 1));
        if (!n || n == -11)
            break;
        if (n == -32)
            continue;
        if (n < 0) {
            errno_line("kmsg", n);
            break;
        }
        scan_lines(buf, (int)n);
        if (i == 7999)
            wl("kmsg truncated");
    }
    wl("close /dev/kmsg");
    sys(57, fd, 0, 0);
    for (int i = 0; i < kept_n; i++) {
        int slot = (kept_i - kept_n + i + KEEP) % KEEP;
        wr("kmsg ");
        wl(kept[slot]);
    }
#endif
}

static void finish(int code) {
    wl("=== End ===");
    call(93, code, 0, 0, 0, 0, 0);
}

static int run(int stage, int front, int id, int node) {
    char path[32];
    struct v4l2_format format;
    struct v4l2_requestbuffers req;
    struct v4l2_buffer buffer;
    struct v4l2_plane planes[2];
    unsigned long maps[2];
    u32 map_len[2];
    maps[0] = maps[1] = 0;
    map_len[0] = map_len[1] = 0;
    int fd = -1, rc, asked = 0, nplanes = 0;
    u32 input = (u32)id;
    s32 input_arg;
    dev_path(path, node);
    alarm_arm(8);
    {
        struct out o;
        o.n = 0;
        oadd(&o, "open ");
        oadd(&o, path);
        oflush(&o);
    }
    fd = (int)sys(56, -100, path, 2);
    if (fd < 0) {
        errno_line("open", fd);
        alarm_off();
        kernel_log();
        wl("result fail");
        finish(1);
    }
    {
        struct out o;
        o.n = 0;
        oadd(&o, "s_input ");
        onum(&o, input);
        oadd(&o, " scenario 0");
        oflush(&o);
    }
    input_arg = (s32)input;
    rc = (int)sys(29, fd, VIDIOC_S_INPUT, &input_arg);
    if (rc < 0) {
        errno_line("s_input", rc);
        goto fail;
    }
    wl("s_input ok");
    if (stage >= 2) {
        u32 w = front ? 652u : 1008u;
        u32 h = front ? 488u : 756u;
        struct out o;
        memzero(&format, (int)sizeof format);
        format.type = MPLANE;
        format.fmt.pix_mp.width = w;
        format.fmt.pix_mp.height = h;
        format.fmt.pix_mp.pixelformat = SBGGR10;
        format.fmt.pix_mp.field = 1;
        format.fmt.pix_mp.num_planes = 2;
        o.n = 0;
        oadd(&o, "s_fmt ");
        onum(&o, w);
        oadd(&o, " ");
        onum(&o, h);
        oadd(&o, " BG10");
        oflush(&o);
        rc = (int)sys(29, fd, VIDIOC_S_FMT, &format);
        if (rc < 0) {
            errno_line("s_fmt", rc);
            goto fail;
        }
        o.n = 0;
        oadd(&o, "s_fmt ok ");
        onum(&o, format.fmt.pix_mp.width);
        oadd(&o, " ");
        onum(&o, format.fmt.pix_mp.height);
        oadd(&o, " planes ");
        onum(&o, format.fmt.pix_mp.num_planes);
        oflush(&o);
        nplanes = format.fmt.pix_mp.num_planes;
    }
    if (stage >= 3) {
        struct out o;
        if (nplanes < 1 || nplanes > 2) {
            wl("planes reject");
            goto fail;
        }
        memzero(&req, (int)sizeof req);
        req.count = 1;
        req.type = MPLANE;
        req.memory = MMAP;
        wl("reqbufs 1");
        rc = (int)sys(29, fd, VIDIOC_REQBUFS, &req);
        if (rc < 0 || !req.count) {
            errno_line("reqbufs", rc < 0 ? rc : -1);
            goto fail;
        }
        asked = 1;
        o.n = 0;
        oadd(&o, "reqbufs ok ");
        onum(&o, req.count);
        oflush(&o);
        memzero(&buffer, (int)sizeof buffer);
        memzero(planes, (int)sizeof planes);
        buffer.type = MPLANE;
        buffer.memory = MMAP;
        buffer.index = 0;
        buffer.m.planes = planes;
        buffer.length = (u32)nplanes;
        wl("querybuf");
        rc = (int)sys(29, fd, VIDIOC_QUERYBUF, &buffer);
        if (rc < 0) {
            errno_line("querybuf", rc);
            goto fail;
        }
        for (int i = 0; i < nplanes; i++) {
            o.n = 0;
            oadd(&o, "plane ");
            onum(&o, (unsigned)i);
            oadd(&o, " length ");
            onum(&o, planes[i].length);
            oflush(&o);
            map_len[i] = planes[i].length;
            maps[i] = 0;
            /* Never mmap here. vb2_ion_mmap reads sg_dma_len, ION leaves it 0 and
               remap_pfn_range hits BUG_ON: kernel panic on 23.12.2026. Pixels
               need an ION buffer passed as DMABUF, as the vendor HAL does. */
            wl("mmap entfaellt, kernel bug");
        }
        wl("kein Bild");
        for (int i = 0; i < nplanes; i++) {
            struct out u;
            if (!maps[i])
                continue;
            u.n = 0;
            oadd(&u, "munmap plane ");
            onum(&u, (unsigned)i);
            oflush(&u);
            call(215, (long)maps[i], (long)map_len[i], 0, 0, 0, 0);
            maps[i] = 0;
        }
        memzero(&req, (int)sizeof req);
        req.type = MPLANE;
        req.memory = MMAP;
        wl("reqbufs 0");
        rc = (int)sys(29, fd, VIDIOC_REQBUFS, &req);
        asked = 0;
        if (rc < 0) {
            errno_line("reqbufs", rc);
            goto fail;
        }
        wl("reqbufs 0 ok");
    }
    wl("close");
    sys(57, fd, 0, 0);
    fd = -1;
    alarm_off();
    kernel_log();
    wl("result ok");
    finish(0);
fail:
    for (int i = 0; i < 2; i++) {
        struct out u;
        if (!maps[i])
            continue;
        u.n = 0;
        oadd(&u, "munmap plane ");
        onum(&u, (unsigned)i);
        oflush(&u);
        call(215, (long)maps[i], (long)map_len[i], 0, 0, 0, 0);
        maps[i] = 0;
    }
    if (asked) {
        memzero(&req, (int)sizeof req);
        req.type = MPLANE;
        req.memory = MMAP;
        wl("reqbufs 0");
        sys(29, fd, VIDIOC_REQBUFS, &req);
    }
    if (fd >= 0) {
        wl("close");
        sys(57, fd, 0, 0);
    }
    alarm_off();
    kernel_log();
    wl("result fail");
    finish(1);
    return 1;
}

#define FW_DIR "/system/vendor/firmware"
#define FW_PARAM ROOT "/sys/module/firmware_class/parameters/path"
#define FW_WAIT ROOT "/sys/class/firmware/timeout"
#define REAR_ID ROOT "/sys/class/camera/rear/rear_sensorid"
static char old_path[256], old_wait[16];
static int fw_changed;
static int write_text(const char *path, const char *text, int n) {
    int fd = (int)sys(56, -100, path, 1), rc;
    if (fd < 0)
        return fd;
    rc = (int)sys(64, fd, text, n);
    sys(57, fd, 0, 0);
    return rc == n ? 0 : rc < 0 ? rc : -5;
}
/* Also called from the alarm handler. An empty path needs its NUL written. */
static void fw_restore(void) {
    if (!fw_changed)
        return;
    fw_changed = 0;
    wl("firmware-pfad zuruecksetzen");
    if (write_text(FW_PARAM, old_path, slen(old_path) ? slen(old_path) : 1) < 0 ||
        write_text(FW_WAIT, old_wait, slen(old_wait)) < 0)
        wl("zuruecksetzen fehlgeschlagen, neustart raeumt auf");
}
static int step(const char *what, long rc) {
    wl(what);
#ifdef LAB_CAMERA
    if (stop_asked)
        return 0; /* fw_close() does not look at it */
#endif
    if (rc >= 0)
        return 1;
    errno_line(what, rc);
    return 0;
}
static int have(const char *name) {
    return step(name, sys(48, -100, name, 4));
}
/* The driver opens /system/vendor/firmware itself for the version. Without that
   file it would copy the firmware from the camera module to /data instead. */
static int fw_mounts(void) {
    enum { RDONLY = 1, NOSUID = 2, NODEV = 4, NOEXEC = 8, BIND = 4096, REC = 16384, PRIVATE = 1 << 18 };
    if (!step("unshare mount", sys(97, 0x20000, 0, 0)) ||
        !step("mount private", call(40, 0, (long)"/", 0, REC | PRIVATE, 0, 0)) ||
        !step("mount tmpfs /data", call(40, (long)"tmpfs", (long)"/data", (long)"tmpfs", NOSUID | NODEV | NOEXEC, (long)"size=16m", 0)) ||
        !step("mkdir", sys(34, -100, "/data/s", 0700)))
        return 0;
#ifdef LAB_CAMERA
    static char event[512];
    int n = read_text(ROOT "/sys/class/block/sda14/uevent", event, (int)sizeof event);
    if (n <= 0 || !contains(event, n, "PARTNAME=SYSTEM")) {
        errno_line("SYSTEM partition", -19);
        return 0;
    }
#endif
#ifdef PROBE_TEST
    if (!step("mount SYSTEM ro", call(40, (long)"/fake/part", (long)"/data/s", 0, BIND, 0, 0)))
#else
    if (!step("mount SYSTEM ro", call(40, (long)(sys(48, -100, "/dev/block/sda14", 0) < 0 ? "/dev/sda14" : "/dev/block/sda14"), (long)"/data/s", (long)"ext4",
                                    RDONLY | NOSUID | NODEV | NOEXEC, (long)"noload", 0)))
#endif
        return 0;
    return step("bind /system", call(40, (long)"/data/s/system", (long)"/system", 0, BIND, 0, 0)) &&
           have(FW_DIR "/fimc_is_fw2_imx260.bin") && have(FW_DIR "/fimc_is_fw2_imx260_d.bin") &&
           have(FW_DIR "/fimc_is_fw2_2l1.bin") && have(FW_DIR "/fimc_is_fw2_2l1_d.bin") &&
           have(FW_DIR "/setfile_4e6.bin") && have(FW_DIR "/setfile_4e6_d.bin");
}
/* Where the driver leaves its notes for the companion chip, all of it in memory. */
static int rear_files(void) {
    return have(FW_DIR "/setfile_2l1.bin") && have(FW_DIR "/setfile_2l1_d.bin") &&
           have(FW_DIR "/companion_fw_2l1.bin") && have(FW_DIR "/companion_fw_2l1_d.bin") &&
           have(FW_DIR "/companion_2l1_master_setfile.bin") && have(FW_DIR "/companion_2l1_master_setfile_d.bin") &&
           have(FW_DIR "/companion_2l1_mode_setfile.bin") && have(FW_DIR "/companion_2l1_mode_setfile_d.bin") &&
           step("mkdir camera", sys(34, -100, "/data/camera", 0700)) &&
           step("mkdir vendor", sys(34, -100, "/data/vendor", 0700)) &&
           step("mkdir vendor/camera", sys(34, -100, "/data/vendor/camera", 0700));
}
#ifdef PROBE_TEST
static long fake_ioctl(u32 cmd, void *arg);
#endif
static long dev_ioctl(int fd, u32 cmd, void *arg) {
#ifdef PROBE_TEST
    static int count;
    char plan[8];
    int n = read_text("/fake/plan", plan, (int)sizeof plan), at = 0;
    (void)fd;
    for (int i = 0; i < n; i++)
        at = at * 10 + plan[i] - '0';
    if (++count == at)
        return -22;
    return fake_ioctl(cmd, arg);
#else
    return sys(29, fd, cmd, arg);
#endif
}
static int fw_open(int node) {
    char path[32];
    struct out o;
    int fd;
    dev_path(path, node);
    o.n = 0;
    oadd(&o, "open ");
    oadd(&o, path);
    oflush(&o);
#ifdef PROBE_TEST
    fd = (int)sys(56, -100, "/dev/null", 2);
#else
    fd = (int)sys(56, -100, path, 2);
#endif
    if (fd < 0)
        errno_line("open", fd);
    return fd;
}
#define VIDIOC_S_CTRL IOC(3, 28, 8)
/* The two cameras. The driver counts its nodes from video100, that is the source. */
static const struct camera {
    int id, source, width, height, stride, step;
    u32 image_len;
} cameras[2] = {{21, 2, 1304, 980, 1968, 2, 0x280000}, {29, 1, 2016, 1512, 3024, 3, 0x480000}};
static const struct camera *cam = &cameras[0];
static int rear, frame_len = 1968 * 980;
static void camera_choose(int which) {
    rear = which;
    cam = &cameras[which];
    s7_w = cam->width;
    s7_h = cam->height;
    s7_stride = cam->stride;
    s7_step = cam->step;
    frame_len = cam->stride * cam->height;
}
enum { NODE_PRE = 109 };
/* module, number of the source node, 0 memory or 1 on the fly, 1 stream leader.
   The enum in fimc-is-groupmgr.h counts, the comment in fimc-is-video.h is wrong. */
#define INPUT(source, otf, leader) (cam->id << 16 | (source) << 8 | (otf) << 4 | (leader))
static int chain_links(int stage) {
    return stage >= 8 ? CHAIN : stage == 7 ? NI0P : 0;
}
static int chain_checked(int stage) {
    char name[80];
    if (rear && (sysfs_name("video", NODE_PRE, name, (int)sizeof name) <= 0 || !eq(name, "exynos-fimc-is-pre0"))) {
        wl("knoten passt nicht: exynos-fimc-is-pre0");
        return 0;
    }
    for (int i = 0; i < chain_links(stage); i++)
        if (sysfs_name("video", chain_node[i].node, name, (int)sizeof name) <= 0 || !eq(name, chain_node[i].name)) {
            wr("knoten passt nicht: ");
            wl(chain_node[i].name);
            return 0;
        }
    return 1;
}
/* Just enough libc for quirc. One arena, emptied before every picture. */
static u8 arena[400 * 1024] __attribute__((aligned(16)));
static unsigned long arena_n;
void *memset(void *d, int c, unsigned long n) {
    for (u8 *p = d; n; n--)
        *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n) {
    u8 *p = d;
    for (const u8 *q = s; n; n--)
        *p++ = *q++;
    return d;
}
void *memmove(void *d, const void *s, unsigned long n) {
    u8 *p = d;
    const u8 *q = s;
    if (p < q)
        return memcpy(d, s, n);
    while (n--)
        p[n] = q[n];
    return d;
}
void *malloc(unsigned long n) {
    void *p = arena + arena_n;
    if (n > sizeof arena - arena_n)
        return 0;
    arena_n = (arena_n + n + 15) & ~15ul;
    return arena_n > sizeof arena ? 0 : p;
}
void *calloc(unsigned long a, unsigned long b) {
    void *p = b && a > sizeof arena / b ? 0 : malloc(a * b);
    return p ? memset(p, 0, a * b) : 0;
}
void free(void *p) {
    (void)p;
}
int abs(int v) {
    return v < 0 ? -v : v;
}
double fabs(double v) {
    return __builtin_fabs(v);
}
double sqrt(double v) {
    return __builtin_sqrt(v);
}
double rint(double v) {
    return __builtin_rint(v);
}

/* Front sensor mode 1, rear mode 7. BG12 as in Samsung's HAL: for BG10 the hardware packs 12 bits
   as well, but the driver sizes the buffer for 10. */
enum { FRAME_MAX = 3024 * 1512, BUFFERS = 4, SPARE_LEN = 0x10000, OUT_MPLANE = 10, DMABUF = 4, SBGGR12 = 0x32314742u,
       YUYV = 0x56595559u };
_Static_assert(1968 * 980 <= 0x280000 && 1968 * 980 % 8 == 0 && FRAME_MAX <= 0x480000 && FRAME_MAX % 8 == 0, "frame");
#define VIDIOC_QBUF IOC(3, 15, 88)
#define VIDIOC_DQBUF IOC(3, 17, 88)
#define VIDIOC_STREAMON IOC(1, 18, 4)
#define VIDIOC_STREAMOFF IOC(1, 19, 4)
#define SENSOR_STREAM 0x009a100e /* V4L2_CID_IS_S_STREAM */
struct ion_alloc {
    unsigned long len, align;
    u32 heaps, flags;
    s32 handle;
};
struct ion_fd {
    s32 handle, fd;
};
_Static_assert(sizeof(struct ion_alloc) == 32, "ion");
#define ION(nr, size) ((u32)(3u << 30 | (size) << 16 | (u32)'I' << 8 | (nr)))

static int pre_fd = -1, ss_fd = -1, taa_fd = -1, node_fd[CHAIN] = {-1, -1, -1, -1, -1}, ion_dev = -1;
static int image_fd[BUFFERS] = {-1, -1, -1, -1}, spare_fd[BUFFERS] = {-1, -1, -1, -1};
static u8 *image[BUFFERS], *spare[BUFFERS];
static int ss_bufs, taa_bufs, ss_on, taa_on, sensor_on, shot_busy;
static u8 raw[FRAME_MAX] __attribute__((aligned(16)));
static struct s7_picture picture;
enum { VIEW_W = 160, VIEW_H = 120 };
static u8 view[VIEW_W * VIEW_H];
static int view_fd = -1, view_left;

/* struct camera2_shot_ext of this kernel (fimc-is-metadata.h, five capture nodes),
   offsets printed from the header itself. 32240 bytes, the driver's plane has 32768. */
enum { M_NODE_VID = 4 + 40, M_BYPASS = 0xf4, M_COLOR = 0x1a0, M_ABERRATION = 0x1fc,
       M_BANDING = 0x210, M_AE_LOCK = 0x218, M_AE_MODE = 0x21c, M_FPS = 0x234, M_AF_MODE = 0x240,
       M_AF_WEIGHT = 0x254, M_AF_STATE = 0x2b4, M_DISTANCE = 0x384, M_STEADY = 0x388, M_GOT_FOCUS = 0x27f0,
       M_AWB_LOCK = 0x25c, M_AWB_MODE = 0x260, M_INTENT = 0x278, M_EFFECT = 0x27c, M_MODE = 0x280,
       M_SCENE = 0x284, M_FLASH = 0x298, M_ISO_MODE = 0x29c, M_ISO = 0x2a0, M_CAMERA = 0x2a8,
       M_DEMOSAIC = 0x2f4, M_EDGE = 0x2f8, M_HOTPIXEL = 0x318, M_NOISE = 0x38c, M_REQUEST = 0x394,
       M_EXPOSURE = 0x3b8, M_DURATION = 0x3c0, M_SENSITIVITY = 0x3c8, M_PATTERN = 0x3dc,
       M_SHADING = 0x3e0, M_STATS = 0x3e8, M_TONEMAP = 0x700, M_FCOUNT = 0x29a0,
       M_GOT_EXPOSURE = 0x29c8, M_GOT_ISO = 0x29d8, M_COMPANION = 0x4734, M_ZOOM = 0x4af0, M_GOT_AGAIN = 0x4ba8, M_GOT_LENS = 0x5fcc,
       M_GOT_DGAIN = 0x4bac, M_MAGIC = 0x7de8, M_END = 32240 };
_Static_assert(M_END <= 32768 && 32768 <= SPARE_LEN, "metadata");

#ifdef PROBE_TEST
/* Hands out /fake/frame in every buffer and refuses what the driver would refuse. */
static long fake_ioctl(u32 cmd, void *arg) {
    static int queued[BUFFERS], count, next, fmt[2], bufs[2], on[2], stream, scaler, shot_last,
               shot_list[BUFFERS], shot_head;
    if (cmd == VIDIOC_S_FMT) {
        fmt[*(u32 *)arg == OUT_MPLANE] = 1;
        if (((struct v4l2_format *)arg)->fmt.pix_mp.pixelformat == YUYV)
            scaler = node_fd[NM0S] >= 0 && node_fd[NM0P] >= 0;
    }
    if (cmd == VIDIOC_REQBUFS) {
        struct v4l2_requestbuffers *r = arg;
        int o = r->type == OUT_MPLANE;
        if (!fmt[o] || on[o] || r->memory != DMABUF)
            return -16;
        bufs[o] = (int)r->count;
    }
    if (cmd == VIDIOC_STREAMON) {
        int o = *(s32 *)arg == OUT_MPLANE;
        if (!bufs[o] || (!o && !on[1]) || !scaler)
            return -22;
        on[o] = 1;
    }
    if (cmd == VIDIOC_STREAMOFF) {
        int o = *(s32 *)arg == OUT_MPLANE;
        if (!on[o] || stream || (o && on[0]))
            return -22;
        on[o] = 0;
    }
    if (cmd == VIDIOC_S_CTRL && ((s32 *)arg)[0] == SENSOR_STREAM) {
        if (((s32 *)arg)[1] && !on[0])
            return -22;
        stream = ((s32 *)arg)[1];
    }
    if (cmd == VIDIOC_QBUF) {
        struct v4l2_buffer *b = arg;
        if (b->type == OUT_MPLANE) {
            unsigned *meta = (unsigned *)spare[b->index % BUFFERS];
            if ((int)b->index >= bufs[1] || !on[1] || !stream || queued[b->index] ||
                (int)b->m.planes[0].bytesused != frame_len || b->m.planes[0].m.fd != image_fd[b->index] ||
                meta[M_MAGIC / 4] != 0x23456789 || (rear && !(meta[M_DISTANCE / 4] >> 31)) ||
                meta[M_FCOUNT / 4] <= (unsigned)shot_last)
                return -22;
            shot_last = (int)meta[M_FCOUNT / 4];
            queued[b->index] = 2;
            shot_list[(shot_head + shot_busy) % BUFFERS] = (int)b->index;
            return 0;
        }
        if ((int)b->index >= bufs[0] || queued[b->index] || b->m.planes[0].length != cam->image_len || b->m.planes[1].length != SPARE_LEN)
            return -22;
        queued[b->index] = 1;
    }
    if (cmd == VIDIOC_DQBUF) {
        struct v4l2_buffer *b = arg;
        if (b->type == OUT_MPLANE) {
            b->flags = sys(48, -100, "/fake/shotbad", 0) ? 0 : 0x40;
            if (!shot_busy)
                return -22;
            b->index = (u32)shot_list[shot_head];
            shot_head = (shot_head + 1) % BUFFERS;
            queued[b->index] = 0;
            return 0;
        }
        int fd = (int)sys(56, -100, "/fake/frame", 0);
        if (!stream || queued[next] != 1)
            return -11;
        b->index = (u32)next;
        b->sequence = (u32)count++;
        *(unsigned *)(spare[next] + M_FCOUNT) = (unsigned)count;
        b->flags = sys(48, -100, "/fake/broken", 0) ? 0 : 0x40;
        queued[next] = 0;
        for (long n = 0, got = 1; got > 0 && n < frame_len; n += got)
            got = sys(63, fd, image[next] + n, frame_len - n);
        sys(57, fd, 0, 0);
        next = (next + 1) % BUFFERS;
    }
    return 0;
}
#endif

/* 1 a picture from the sensor, 2 a finished request, 3 both */
static long poll_nodes(int ms) {
    struct {
        s32 fd;
        short events, revents;
    } p[2] = {{ss_fd, 1, 0}, {taa_fd, 4, 0}};
    long t[2] = {ms / 1000, ms % 1000 * 1000000L}, rc;
#ifdef PROBE_TEST
    /* Losing the terminal must not matter, the time limit must clean up. */
    if (sys(48, -100, "/fake/hang", 0) == 0)
        for (int i = 0, sig[] = {1, 13, 14}; i < 3; i++)
            sys(129, sys(172, 0, 0, 0), sig[i], 0);
#ifdef LAB_CAMERA
    static int pictures;
    if (++pictures == 40 && sys(48, -100, "/fake/term", 0) == 0)
        for (int i = 0; i < 3; i++)
            sys(129, sys(172, 0, 0, 0), 15, 0);
#endif
    return (shot_busy < BUFFERS && sys(48, -100, "/fake/silent", 0)) |
           (shot_busy && sys(48, -100, "/fake/shothang", 0)) << 1;
#endif
    rc = call(73, (long)p, shot_busy ? 2 : 1, (long)t, 0, 8, 0);
    if (rc <= 0)
        return rc;
    rc = (p[0].revents & 1) | (p[1].revents & 4) >> 1;
    return rc ? rc : -5;
}
static int ion_buffer(int len, int *out) {
#ifdef PROBE_TEST
    *out = (int)sys(279, "x", 0, 0);
    return *out >= 0 && sys(46, *out, len, 0) == 0;
#else
    struct ion_alloc a = {(unsigned long)len, 4096, 1, 0, 0};
    struct ion_fd f;
    long rc = sys(29, ion_dev, ION(0, 32), &a);
    if (rc < 0) {
        errno_line("ion alloc", rc);
        return 0;
    }
    f.handle = a.handle;
    f.fd = -1;
    rc = sys(29, ion_dev, ION(4, 8), &f);
    sys(29, ion_dev, ION(1, 4), &a.handle);
    if (rc < 0 || f.fd < 0) {
        errno_line("ion share", rc < 0 ? rc : -9);
        return 0;
    }
    *out = f.fd;
    return 1;
#endif
}
static long buffers(int fd, u32 type, u32 count) {
    struct v4l2_requestbuffers req;
    long rc;
    memzero(&req, (int)sizeof req);
    req.count = count;
    req.type = type;
    req.memory = DMABUF;
    rc = dev_ioctl(fd, VIDIOC_REQBUFS, &req);
    return rc < 0 ? rc : req.count != count ? -12 : 0;
}
static long set_format(int fd, u32 type, u32 width, u32 height, u32 pixels) {
    struct v4l2_format f;
    memzero(&f, (int)sizeof f);
    f.type = type;
    f.fmt.pix_mp.width = width;
    f.fmt.pix_mp.height = height;
    f.fmt.pix_mp.pixelformat = pixels;
    f.fmt.pix_mp.field = 1;
    f.fmt.pix_mp.num_planes = 2;
    return dev_ioctl(fd, VIDIOC_S_FMT, &f);
}
static long sensor_stream(int on) {
    s32 ctrl[2] = {SENSOR_STREAM, on};
    return dev_ioctl(ss_fd, VIDIOC_S_CTRL, ctrl);
}
static void frame_buffer(struct v4l2_buffer *b, struct v4l2_plane *planes) {
    memzero(b, (int)sizeof *b);
    memzero(planes, 2 * (int)sizeof *planes);
    b->type = MPLANE;
    b->memory = DMABUF;
    b->m.planes = planes;
    b->length = 2;
}
static long queue_frame(int i) {
    struct v4l2_buffer b;
    struct v4l2_plane planes[2];
    frame_buffer(&b, planes);
    b.index = (u32)i;
    planes[0].m.fd = image_fd[i];
    planes[0].length = cam->image_len;
    planes[1].m.fd = spare_fd[i];
    planes[1].length = SPARE_LEN;
    return dev_ioctl(ss_fd, VIDIOC_QBUF, &b);
}
/* Hands a picture back to the image processor. With it goes what the next exposures
   shall be, and only the firmware can tell the sensor. */
static u32 af_state; /* what the firmware reported last */
static long shot_send(int index) {
    static u32 number;
    struct v4l2_buffer b;
    struct v4l2_plane planes[2];
    volatile unsigned *m = (volatile unsigned *)spare[index];
    unsigned frame = m[M_FCOUNT / 4]; /* the driver counted it */
    static const unsigned short set[][2] = {
        {M_NODE_VID, 12}, {M_BYPASS, 1}, {M_BYPASS + 4, 1}, {M_BYPASS + 8, 1}, {M_BYPASS + 12, 1},
        {M_COLOR, 2}, {M_ABERRATION, 1}, {M_BANDING, 4}, {M_AE_LOCK, 1}, {M_AE_MODE, 100},
        {M_FPS, 15}, {M_FPS + 4, 30}, {M_AF_MODE, 1}, {M_AWB_LOCK, 1}, {M_AWB_MODE, 2},
        {M_INTENT, 1}, {M_EFFECT, 1}, {M_MODE, 2}, {M_SCENE, 1}, {M_FLASH, 1}, {M_ISO_MODE, 1},
        {M_CAMERA, 1}, {M_DEMOSAIC, 1}, {M_EDGE, 1}, {M_HOTPIXEL, 1}, {M_NOISE, 1},
        {M_REQUEST + 8, 1}, {M_PATTERN, 1}, {M_SHADING, 1}, {M_STATS, 1}, {M_STATS + 4, 1},
        {M_STATS + 8, 1}, {M_STATS + 12, 1}, {M_STATS + 16, 1}, {M_TONEMAP, 2}};
    long rc;
    for (int i = 0; i < 32768 / 4; i++)
        m[i] = 0;
    for (unsigned i = 0; i < sizeof set / sizeof *set; i++)
        m[set[i][0] / 4] = set[i][1];
    m[M_REQUEST / 4] = m[M_REQUEST / 4 + 1] = ++number;
    if (rear) {
        m[M_CAMERA / 4] = 2;
        m[M_AF_MODE / 4] = 5; /* the firmware keeps focusing by itself */
        m[M_AF_WEIGHT / 4] = 1000;
        m[M_STEADY / 4] = 100;
        /* -1.0: not set. From 0.0 up it is a distance, the firmware then holds the
           lens there and never focuses. */
        m[M_DISTANCE / 4] = 0xbf800000;
        m[M_AF_STATE / 4] = af_state;
        /* The companion chip: no HDR and no tone curve, its own focus pixels, lens
           shading and defect pixels corrected. 0 is not a valid value here. */
        static const u8 companion[8] = {1, 1, 2, 1, 2, 2, 1, 1};
        for (int i = 0; i < 8; i++)
            m[M_COMPANION / 4 + i] = companion[i];
    }
    m[M_DURATION / 4] = 33333333;
    m[M_ZOOM / 4] = 0x3f800000; /* 1.0 */
    m[M_FCOUNT / 4] = frame;
    m[M_MAGIC / 4] = 0x23456789;
    __sync_synchronize();
    frame_buffer(&b, planes);
    b.type = OUT_MPLANE;
    b.index = (u32)index;
    planes[0].m.fd = image_fd[index];
    planes[0].length = cam->image_len;
    planes[0].bytesused = (u32)frame_len;
    planes[1].m.fd = spare_fd[index];
    planes[1].length = SPARE_LEN;
    planes[1].bytesused = 32768;
    rc = dev_ioctl(taa_fd, VIDIOC_QBUF, &b);
    shot_busy += rc >= 0;
    return rc;
}
/* Takes one finished request: its picture, or < 0. The firmware may refuse it. */
static long shot_done(int *refused) {
    struct v4l2_buffer b;
    struct v4l2_plane planes[2];
    long rc;
    frame_buffer(&b, planes);
    b.type = OUT_MPLANE;
    rc = dev_ioctl(taa_fd, VIDIOC_DQBUF, &b);
    if (rc < 0 || b.index >= BUFFERS)
        return rc < 0 ? rc : -34;
    shot_busy--;
    *refused = b.flags >> 6 & 1;
    af_state = ((volatile unsigned *)spare[b.index])[M_GOT_FOCUS / 4];
    return b.index;
}
static void shot_describe(int index, int good, int bad) {
    volatile unsigned *m = (volatile unsigned *)spare[index];
    struct out o;
    o.n = 0;
    oadd(&o, "auftraege ");
    onum(&o, (unsigned)good);
    oadd(&o, " abgelehnt ");
    onum(&o, (unsigned)bad);
    oadd(&o, " belichtung us ");
    onum(&o, (unsigned)(*(volatile unsigned long *)&m[M_GOT_EXPOSURE / 4] / 1000));
    oadd(&o, " iso ");
    onum(&o, m[M_GOT_ISO / 4]);
    oadd(&o, " analog ");
    onum(&o, m[M_GOT_AGAIN / 4]);
    oadd(&o, " digital ");
    onum(&o, m[M_GOT_DGAIN / 4]);
    if (rear) {
        oadd(&o, " fokus ");
        onum(&o, m[M_GOT_FOCUS / 4]);
        oadd(&o, " linse ");
        onum(&o, m[M_GOT_LENS / 4]);
        oadd(&o, " von ");
        onum(&o, m[M_GOT_LENS / 4 - 2]);
        oadd(&o, " bis ");
        onum(&o, m[M_GOT_LENS / 4 - 1]);
    }
    oflush(&o);
}
/* The only way out once a node is open, also for the time limit. The driver needs
   exactly this order: closing a node that still streams stops it too late. */
static void fw_close(void) {
    s32 type;
#ifdef LAB_CAMERA
    term_ignore();
#endif
    if (sensor_on)
        step("sensor aus", sensor_stream(0));
    sensor_on = 0;
    type = MPLANE;
    if (ss_on)
        step("streamoff ss", dev_ioctl(ss_fd, VIDIOC_STREAMOFF, &type));
    ss_on = 0;
    type = OUT_MPLANE;
    if (taa_on)
        step("streamoff 30s", dev_ioctl(taa_fd, VIDIOC_STREAMOFF, &type));
    taa_on = 0;
    if (ss_bufs)
        step("reqbufs 0 ss", buffers(ss_fd, MPLANE, 0));
    if (taa_bufs)
        step("reqbufs 0 30s", buffers(taa_fd, OUT_MPLANE, 0));
    ss_bufs = taa_bufs = 0;
    /* First, while the firmware still runs: closing it puts the rear sensor to sleep. */
    if (pre_fd >= 0) {
        wl("close pre");
        sys(57, pre_fd, 0, 0);
        pre_fd = -1;
    }
    for (int i = CHAIN - 1; i >= 0; i--)
        if (node_fd[i] >= 0) {
            wr("close ");
            wl(chain_node[i].name);
            sys(57, node_fd[i], 0, 0);
            node_fd[i] = -1;
        }
    /* The chain first, its power-down still needs the sensor's resource. */
    if (taa_fd >= 0) {
        wl("close 30s");
        sys(57, taa_fd, 0, 0);
        taa_fd = -1;
    }
    if (ss_fd >= 0) {
        wl("close ss");
        sys(57, ss_fd, 0, 0);
        ss_fd = -1;
    }
    shot_busy = 0;
    for (int i = 0; i < BUFFERS; i++) {
        if (spare[i])
            call(215, (long)spare[i], SPARE_LEN, 0, 0, 0, 0);
        spare[i] = 0;
        if (image[i]) {
            memzero(image[i], frame_len);
            call(215, (long)image[i], cam->image_len, 0, 0, 0, 0);
            image[i] = 0;
        }
        if (image_fd[i] >= 0)
            sys(57, image_fd[i], 0, 0);
        if (spare_fd[i] >= 0)
            sys(57, spare_fd[i], 0, 0);
        image_fd[i] = spare_fd[i] = -1;
    }
    memzero(raw, (int)sizeof raw);
    memzero(view, sizeof view);
#ifdef LAB_CAMERA
    memzero(record, sizeof record);
    record_left = 0;
#endif
    if (view_fd >= 0)
        sys(57, view_fd, 0, 0);
    view_fd = -1;
    memzero(&picture, (int)sizeof picture);
    memzero(arena, (int)sizeof arena);
    if (ion_dev >= 0) {
        wl("bildspeicher geloescht");
        sys(57, ion_dev, 0, 0);
        ion_dev = -1;
    }
}
static long now_ms(void) {
    long t[2] = {0, 0};
    sys(113, 1, t, 0);
    return t[0] * 1000 + t[1] / 1000000;
}
/* Do the lines lie below each other? The offset at which they match best, in pixels. */
static int line_shift(void) {
    int best = 0;
    long least = -1;
    for (int d = -32; d <= 32; d += 2) {
        long sum = 0;
        for (int y = 100; y < s7_h - 100; y += 20)
            for (int x = 100; x < s7_w - 100; x += 3) {
                int v = s7_pixel(raw, x, y) - s7_pixel(raw, x + d, y + 2);
                sum += v < 0 ? -v : v;
            }
        if (least < 0 || sum < least || (sum == least && !d)) {
            least = sum;
            best = d;
        }
    }
    return best;
}
/* Of 1000 neighbours, how many differ by a quarter of the contrast? Blur has none. */
static int sharpness(void) {
    int n = 0;
    for (int i = 0; i < QR_W * QR_H - 2; i++) {
        int v = picture.gray[i] - picture.gray[i + 2];
        n += v > 64 || v < -64;
    }
    return n / (QR_W * QR_H / 1000);
}
static unsigned focus; /* 2 searching, 3 found, 7 not found */
static void describe(int number) {
    struct out o;
    o.n = 0;
    oadd(&o, "bild ");
    onum(&o, (unsigned)number);
    oadd(&o, " dunkel ");
    onum(&o, (unsigned)picture.dark);
    oadd(&o, " mitte ");
    onum(&o, (unsigned)picture.middle);
    oadd(&o, " hell ");
    onum(&o, (unsigned)picture.bright);
    oadd(&o, " scharf ");
    onum(&o, (unsigned)sharpness());
    if (rear) {
        oadd(&o, " fokus ");
        onum(&o, focus);
    }
    int shift = line_shift();
    oadd(&o, shift < 0 ? " versatz -" : " versatz ");
    onum(&o, (unsigned)(shift < 0 ? -shift : shift));
    oflush(&o);
}
#ifdef LAB_CAMERA
static void record_push(void) {
    while (record_left) {
        long n = sys(64, 1, record + record_size - record_left, record_left);
        if (n <= 0)
            break;
        record_left -= (int)n;
    }
}
/* Waits, unlike a picture, but never longer than the service may be busy. */
static void record_flush(void) {
    long end = now_ms() + 2000;
    while (record_push(), record_left && now_ms() < end) {
        long pause[2] = {0, 5000000};
        sys(101, pause, 0, 0);
    }
}
static void record_send(char type, const char *a, int an, const char *b, int bn) {
    record_flush();
    if (record_left)
        return;
    record[0] = (u8)type;
    memcpy(record + 1, a, (unsigned long)an);
    memcpy(record + 1 + an, b, (unsigned long)bn);
    record_left = record_size = 1 + an + bn;
    record_flush();
    memzero(record, record_size);
}
static void text_send(char type, const char *text) {
    static int told;
    char line[32];
    if (type == 'E' && told++)
        return; /* only the first reason */
    memzero(line, 32);
    for (int i = 0; i < 31 && text[i]; i++)
        line[i] = text[i];
    record_send(type, line, 32, line, 0);
}
/* The viewfinder on the display, upright and as in a mirror: the sensor lies on its
   side (270 degrees). The rear one lies on the other side and shows no mirror image,
   the picture moves like the world behind the phone. A picture the service has not taken yet costs the next one. */
static void lab_view(int steady) {
    static int low, high;
    if (steady || !high) {
        low = picture.dark;
        high = picture.bright;
    }
    record_push();
    if (record_left)
        return;
    record[0] = 'V';
    for (int y = 0; y < VIEW_Y; y++)
        for (int x = 0; x < VIEW_X; x++) {
            int wide = 4 * s7_step, ry = s7_h / 2 - wide * VIEW_X / 2 + (VIEW_X - 1 - x) * wide;
            int rx = s7_w / 2 - wide * VIEW_Y / 2 + (rear ? y : VIEW_Y - 1 - y) * wide;
            int v = (s7_pixel(raw, rx, ry) + s7_pixel(raw, rx + 1, ry) +
                     s7_pixel(raw, rx, ry + 1) + s7_pixel(raw, rx + 1, ry + 1)) / 4;
            v = (v - low) * 255 / (high > low ? high - low : 1);
            record[1 + y * VIEW_X + x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    record_left = record_size = sizeof record;
    record_push();
}
#endif
static int find_qr(void) {
    static const char *last;
    char ssid[33], pass[64];
    const char *why;
    int test;
    arena_n = 0;
    why = qr_frame_read(QR_SBGGR8, QR_W, QR_H, QR_W, picture.gray, (int)sizeof picture.gray,
                        ssid, (int)sizeof ssid, pass, (int)sizeof pass);
#ifdef LAB_CAMERA
    if (!why)
        record_send('Q', ssid, (int)sizeof ssid, pass, (int)sizeof pass);
    else if (!eq(why, "NO QR CODE") && (!last || !eq(last, why)))
        text_send('N', why);
#endif
    test = !why && eq(ssid, "ProbeNetz") && eq(pass, "probepass");
    qr_frame_wipe(ssid, (int)sizeof ssid);
    qr_frame_wipe(pass, (int)sizeof pass);
#ifndef LAB_CAMERA
    if (qr_corners) {
        struct out o;
        o.n = 0;
        oadd(&o, "qr ecken ");
        onum(&o, (unsigned)qr_corners);
        oadd(&o, " codes ");
        onum(&o, (unsigned)qr_codes);
        oflush(&o);
    }
#endif
    if (!why) {
        wl(test ? "qr test-code erkannt" : "qr anderer wlan-code, inhalt nicht ausgegeben");
        return 1;
    }
    if (!eq(why, "NO QR CODE") && (!last || !eq(last, why))) {
        wr("qr ");
        wl(why);
        last = why;
    }
    return 0;
}
/* The viewfinder: a small mirrored picture for the person aiming, into a pipe that
   the computer shows and does not keep. Never waits, a slow reader loses pictures. */
static void view_send(void) {
    int span = picture.bright > picture.dark ? picture.bright - picture.dark : 1;
    if (view_fd < 0)
        view_fd = (int)call(56, -100, (long)"/tmp/sucher", 04001, 0, 0, 0);
    if (view_fd < 0)
        return;
    if (!view_left) {
        for (int y = 0; y < VIEW_H; y++)
            for (int x = 0; x < VIEW_W; x++) {
                int wide = 4 * s7_step, ry = s7_h / 2 - wide * VIEW_H / 2 + y * wide;
                int rx = s7_w / 2 - wide * VIEW_W / 2 + (rear ? x : VIEW_W - 1 - x) * wide;
                int v = (s7_pixel(raw, rx, ry) + s7_pixel(raw, rx + 1, ry) +
                         s7_pixel(raw, rx, ry + 1) + s7_pixel(raw, rx + 1, ry + 1)) / 4;
                v = (v - picture.dark) * 255 / span;
                view[y * VIEW_W + x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
            }
        view_left = sizeof view;
    }
    for (long n; view_left; view_left -= (int)n) {
        n = sys(64, view_fd, view + sizeof view - view_left, view_left);
        if (n <= 0)
            break;
    }
}
/* The picture lies in uncached memory: read it once, 64 bytes at a time. */
static void raw_copy(const u8 *from, int n) {
    u8 *to = raw;
    for (; n > 0; n -= 64)
        __asm__ volatile("ldnp q0, q1, [%0]\n\tldnp q2, q3, [%0, #32]\n\t"
                         "stp q0, q1, [%1], #32\n\tstp q2, q3, [%1], #32\n\tadd %0, %0, #64"
                         : "+r"(from), "+r"(to) : : "v0", "v1", "v2", "v3", "memory");
}
static int watch(void) {
#ifdef PROBE_TEST
    long end = now_ms() + 5000;
#elif defined LAB_CAMERA
    long end = now_ms() + 90000;
#else
#ifndef WATCH_MS
#define WATCH_MS 240000
#endif
    long end = now_ms() + WATCH_MS;
#endif
    long moved = now_ms(), looked = 0, rc = 0;
    int good = 0, bad = 0, quiet = 0, qr = 0, shots = 0, refused = 0, seen = 0;
    struct out o;
    wl("kamera nimmt auf, qr-code davorhalten, hoechstens 4 min");
    while (!qr &&
#ifdef LAB_CAMERA
           !stop_asked &&
#endif
           bad < 20 && quiet < 10 && now_ms() < end) {
        struct v4l2_buffer b;
        struct v4l2_plane planes[2];
        int ready = -1;
        long events;
        /* An unanswered request makes the kernel panic after 2 to 3 s, but only while
           the sensor runs. So leave long before, the way out stops the sensor first. */
        if (shot_busy && now_ms() - moved > 800) {
            wl("auftrag ohne antwort, sensor wird abgeschaltet");
            break;
        }
        events = rc = poll_nodes(200);
        if (rc < 0) {
            errno_line("poll", rc);
            break;
        }
        if (!rc && !shot_busy) {
            wl("kein bild");
            quiet++;
            continue;
        }
        if (events & 1) {
            quiet = 0;
            frame_buffer(&b, planes);
            rc = dev_ioctl(ss_fd, VIDIOC_DQBUF, &b);
            if (rc < 0 || b.index >= BUFFERS) {
                errno_line("dqbuf", rc < 0 ? rc : -34);
                break;
            }
            if (b.flags & 0x40) {
                bad++;
                rc = queue_frame((int)b.index);
            } else {
                good++;
                if (!shot_busy)
                    moved = now_ms();
                if (refused < 20)
                    rc = shot_send((int)b.index);
                else
                    ready = (int)b.index;
            }
            if (rc < 0) {
                errno_line("auftrag", rc);
                break;
            }
        }
        if (events & 2) {
            int no = 0, done;
            rc = done = (int)shot_done(&no);
            if (rc < 0) {
                errno_line("antwort", rc);
                break;
            }
            moved = now_ms();
            shots += !no;
            refused += no;
            if (shots + refused <= 3 || (shots + refused) % 100 == 0 || refused == 20)
                shot_describe(done, shots, refused);
            if (ready >= 0) {
                rc = queue_frame(ready);
                if (rc < 0) {
                    errno_line("qbuf", rc);
                    break;
                }
            }
            ready = done;
        }
        if (ready < 0)
            continue;
        /* Looking takes 0.1 s, the firmware wants its answers quickly in between. */
        if (now_ms() - looked >= 60) {
            raw_copy(image[ready], frame_len);
            focus = ((volatile unsigned *)spare[ready])[M_GOT_FOCUS / 4];
            s7_prepare(&picture, raw, seen % (rear ? 4 : 3));
#ifdef LAB_CAMERA
            lab_view(seen % (rear ? 4 : 3) < 2);
            if (seen == 3)
                describe(seen);
#else
            view_send();
            if (seen < 3 || seen % 10 == 0)
                describe(seen);
#endif
            /* The first pictures are still settling. */
            if (seen++ >= 3)
                qr = find_qr();
            looked = now_ms();
        }
        rc = queue_frame(ready);
        if (rc < 0) {
            errno_line("qbuf", rc);
            break;
        }
    }
    /* The last requests end while the sensor still runs. */
    for (int no; shot_busy && now_ms() - moved < 800;) {
        rc = poll_nodes(20);
        if (rc < 0 || (rc & 2 && shot_done(&no) < 0))
            break;
    }
    o.n = 0;
    oadd(&o, "bilder gut ");
    onum(&o, (unsigned)good);
    oadd(&o, " fehlerhaft ");
    onum(&o, (unsigned)bad);
    oflush(&o);
    if (!qr)
        wl("kein qr-code erkannt");
#ifdef LAB_CAMERA
    if (!qr && !stop_asked)
        text_send('E', good && now_ms() >= end ? "NO WI-FI CODE FOUND" : fail_text[0] ? fail_text : "NO PICTURE");
#endif
    return good > 0;
}
static int capture(int stage) {
    s32 type;
    if (!step(rear ? "s_fmt ss 2016 1512 BG12" : "s_fmt ss 1304 980 BG12",
              set_format(ss_fd, MPLANE, (u32)cam->width, (u32)cam->height, SBGGR12)) ||
        !step("s_fmt 30s", set_format(taa_fd, OUT_MPLANE, (u32)cam->width, (u32)cam->height, SBGGR12)) ||
        /* No picture is taken here. But the firmware always starts the scaler, and the
           driver reads this node's format then without a check: without it, a panic. */
        !step("s_fmt m0p", set_format(node_fd[NM0P], MPLANE, 1280, 720, YUYV)))
        return 0;
#ifdef PROBE_TEST
    ion_dev = (int)sys(56, -100, "/dev/null", 2);
#else
    ion_dev = (int)sys(56, -100, "/dev/ion", 0);
#endif
    if (!step("open /dev/ion", ion_dev))
        return 0;
    for (int i = 0; i < BUFFERS; i++) {
        long p;
        if (!ion_buffer(cam->image_len, &image_fd[i]) || !ion_buffer(SPARE_LEN, &spare_fd[i]))
            return 0;
        /* The map belongs to ION, never to the video node: that one panics. */
        p = call(222, 0, cam->image_len, 3, 1, image_fd[i], 0);
        if (p < 0 && p > -4096) {
            errno_line("mmap ion", p);
            return 0;
        }
        image[i] = (u8 *)p;
        p = call(222, 0, SPARE_LEN, 3, 1, spare_fd[i], 0);
        if (p < 0 && p > -4096) {
            errno_line("mmap ion", p);
            return 0;
        }
        spare[i] = (u8 *)p;
    }
    wl("bildspeicher bereit");
    /* Set before the call: after a failure freeing again is harmless. */
    ss_bufs = 1;
    if (!step("reqbufs 4 ss", buffers(ss_fd, MPLANE, BUFFERS)))
        return 0;
    for (int i = 0; i < BUFFERS; i++)
        if (!step("qbuf", queue_frame(i)))
            return 0;
    if (stage < 10)
        return 1;
    taa_bufs = 1;
    if (!step("reqbufs 4 30s", buffers(taa_fd, OUT_MPLANE, BUFFERS)))
        return 0;
    /* This tells the firmware the sensor mode. */
    /* The flags come first, so a time limit inside the call undoes it too. */
    type = OUT_MPLANE;
    taa_on = 1;
    if (!step("streamon 30s", dev_ioctl(taa_fd, VIDIOC_STREAMON, &type)))
        return 0;
    if (stage < 11)
        return 1;
    type = MPLANE;
    ss_on = 1;
    if (!step("streamon ss", dev_ioctl(ss_fd, VIDIOC_STREAMON, &type)))
        return 0;
    sensor_on = 1;
    if (!step("sensor an", sensor_stream(1)))
        return 0;
    return watch();
}
/* Never QUERYCAP: on video130 and above it reads a wrong pointer and panics. */
static void run_fw(int stage, int ss, int taa) {
    char id[24];
    struct out o;
#ifdef PROBE_TEST
    long pause[2] = {0, 1000000};
#else
    long pause[2] = {1, 0};
#endif
    int ok = 0, n, links = chain_links(stage);
    s32 input = cam->id;
    /* V4L2_CID_IS_END_OF_STREAM = camera class 0x009a0000 | 0x1000, + 58 */
    s32 ctrl[2] = {0x009a103a, 1};
    if (!fw_mounts() || (rear && !rear_files()))
        goto done;
    if (read_text(FW_PARAM, old_path, (int)sizeof old_path) < 0 ||
        read_text(FW_WAIT, old_wait, (int)sizeof old_wait) <= 0) {
        wl("firmware_class nicht lesbar");
        goto done;
    }
    signals_ignore();
#ifdef LAB_CAMERA
    alarm_arm(120);
#else
    alarm_arm(stage >= 11 ? 290 : 40);
#endif
    fw_changed = 1;
    /* The user helper would block for 60 s on a missing file. */
    if (!step("firmware timeout 2", write_text(FW_WAIT, "2", 1)) ||
        !step("firmware path", write_text(FW_PARAM, FW_DIR, (int)sizeof FW_DIR - 1)))
        goto done;
    /* The front camera takes its firmware name from the rear module. Only this
       read fills it in; it reads the rear module's memory and writes nothing. */
    wl("read rear_sensorid");
    n = read_text(REAR_ID, id, (int)sizeof id);
    if (n <= 0) {
        errno_line("rear_sensorid", n);
        goto done;
    }
    o.n = 0;
    oadd(&o, "rear_sensorid ");
    oadd(&o, id);
    oflush(&o);
    if (!eq(id, "109") && !eq(id, "29")) {
        wl("unbekannte rueckkamera");
        goto done;
    }
    if (rear) {
        /* Without the companion chip ready the driver stops the whole kernel (BUG in
           fimc_is_ischain_init), so nothing else is opened before this worked. */
        if (!eq(id, "29")) {
            wl("companion nur fuer sensor 29");
            goto done;
        }
        pre_fd = fw_open(NODE_PRE);
        if (pre_fd < 0 || !step("s_input pre", dev_ioctl(pre_fd, VIDIOC_S_INPUT, &input)))
            goto done;
    }
    if (stage >= 5) {
        ss_fd = fw_open(ss);
        if (ss_fd < 0 || !step("s_input sensor", dev_ioctl(ss_fd, VIDIOC_S_INPUT, &input)))
            goto done;
        taa_fd = fw_open(taa);
        if (taa_fd < 0)
            goto done;
        /* All nodes before END_OF_STREAM, later ones land on another stream. */
        for (int i = 0; i < links; i++)
            if ((node_fd[i] = fw_open(chain_node[i].node)) < 0)
                goto done;
        if (!step("end_of_stream", dev_ioctl(taa_fd, VIDIOC_S_CTRL, ctrl)))
            goto done;
        wl("firmware geladen, 1 s warten");
        sys(101, pause, 0, 0);
    }
    if (stage >= 6) {
        /* The last S_INPUT of the chain talks to the firmware. */
        input = INPUT(cam->source, 0, 1);
        if (!step("s_input 30s", dev_ioctl(taa_fd, VIDIOC_S_INPUT, &input)))
            goto done;
        input = INPUT(12, 1, 0);
        if (stage >= 7 && !step("s_input i0s", dev_ioctl(node_fd[NI0S], VIDIOC_S_INPUT, &input)))
            goto done;
        input = INPUT(32, 1, 0);
        if (stage >= 8 && !step("s_input m0s", dev_ioctl(node_fd[NM0S], VIDIOC_S_INPUT, &input)))
            goto done;
        wl("firmware antwortet");
    }
    if (stage >= 9 && !capture(stage))
        goto done;
    ok = 1;
done:
#ifdef LAB_CAMERA
    if (!ok && !stop_asked)
        text_send('E', fail_text[0] ? fail_text : "CAMERA NOT READY");
#endif
    /* From here on every step ends by itself, the handler must not cut in. */
    alarm_off();
    fw_close();
    fw_restore();
    kernel_log();
    wl(ok ? "result ok" : "result fail");
    finish(!ok);
}

static int arg_num(const char *s, int *out) {
    int n = 0;
    if (!s || !*s)
        return 0;
    while (*s) {
        if (*s < '0' || *s > '9')
            return 0;
        n = n * 10 + (*s - '0');
        if (n > 99)
            return 0;
        s++;
    }
    *out = n;
    return 1;
}

__attribute__((used)) static void probe_main(long argc, char **argv) {
#ifdef LAB_CAMERA
    camera_choose(!(argc > 1 && eq(argv[1], "front")));
    signals_ignore();
    sys(25, 1, 4, 04001); /* F_SETFL O_WRONLY | O_NONBLOCK */
    scan_sysfs();
    int node = rear ? node_ss0 : node_ss1;
    if (sys(48, -100, rear ? ROOT "/sys/bus/platform/devices/fimc-is_sensor_2l1@5A/driver" :
                             ROOT "/sys/bus/platform/devices/fimc-is_sensor_4e6@6A/driver", 0) < 0 ||
        node < 0 || node >= 130 || node_30s < 0 || node_30s >= 130 || !chain_checked(11)) {
        text_send('E', rear ? "NO REAR CAMERA" : "NO FRONT CAMERA");
        finish(2);
    }
    run_fw(11, node, node_30s);
}
#else
    int stage = 1, front = 1, got_stage = 0, got_cam = 0;
    int id = -1, node = -1;
    struct out o;
    wl("=== Camera 2 ===");
    for (long i = 1; i < argc; i++) {
        int n;
        if (arg_num(argv[i], &n)) {
            if (got_stage)
                goto badarg;
            stage = n;
            got_stage = 1;
        } else if (eq(argv[i], "front") || eq(argv[i], "rear")) {
            if (got_cam)
                goto badarg;
            front = eq(argv[i], "front");
            got_cam = 1;
        } else {
            goto badarg;
        }
    }
    o.n = 0;
    oadd(&o, "stufe ");
    onum(&o, (unsigned)stage);
    oadd(&o, front ? " kamera front" : " kamera rear");
    oflush(&o);
    if (stage < 1)
        goto badarg;
    if (stage > 11) {
        wl("hoechstens stufe 11");
        wl("result omitted");
        finish(2);
    }
    scan_sysfs();
    if (front) {
        /* The subdev is registered only by S_INPUT, so its name is never in sysfs
           before. The bound platform device is what exists after probe. The board
           file puts only this one on ss1; both c2 variants sit on ss0 and ss5. */
        if (sys(48, -100, ROOT "/sys/bus/platform/devices/fimc-is_sensor_4e6@6A/driver", 0) < 0) {
            wl("kein gebundenes fimc-is_sensor_4e6@6A");
            wl("result refused");
            finish(2);
        }
        id = 21;
        node = node_ss1;
    } else {
        /* As in front: from stage 4 on the bound platform device counts. */
        int a = has_id(29), b = has_id(109);
        if (stage > 3)
            a = sys(48, -100, ROOT "/sys/bus/platform/devices/fimc-is_sensor_2l1@5A/driver", 0) >= 0, b = 0;
        if (a && b) {
            wl("sensor-subdev 29 und 109 beide da");
            wl("result refused");
            finish(2);
        }
        if (!a && !b) {
            wl("kein sensor-subdev 29 oder 109");
            wl("result refused");
            finish(2);
        }
        id = a ? 29 : 109;
        if (stage > 3)
            camera_choose(1);
        node = node_ss0;
    }
    if (node < 0) {
        wl("sensorknoten nicht im sysfs");
        wl("result refused");
        finish(2);
    }
    if (node >= 130) {
        wl("knoten in video130-174, nicht geoeffnet");
        wl("result refused");
        finish(2);
    }
    o.n = 0;
    oadd(&o, "wahl id ");
    onum(&o, (unsigned)id);
    oadd(&o, " video ");
    onum(&o, (unsigned)node);
    oflush(&o);
    if (stage > 3) {
        if (node_30s < 0 || node_30s >= 130) {
            wl("knoten 30s fehlt");
            wl("result refused");
            finish(2);
        }
        if (!chain_checked(stage)) {
            wl("result refused");
            finish(2);
        }
        run_fw(stage, node, node_30s);
    }
    run(stage, front, id, node);
badarg:
    wl("usage: camera-probe2 [stufe] [front|rear]");
    wl("result refused");
    finish(2);
}
#endif

/* Linux starts the process with argc at [sp] and argv just above it.
   A C function would read x0/x1, which are zero at process entry. */
asm(
    ".section .text._start,\"ax\"\n"
    ".global _start\n"
    ".type _start, %function\n"
    ".balign 4\n"
    "_start:\n"
    "\tldr x0, [sp]\n"
    "\tadd x1, sp, #8\n"
    "\tb probe_main\n"
    ".size _start, . - _start\n"
);
