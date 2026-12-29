#!/usr/bin/env python3
# Synthetic Bayer frames for qr_frame_read. SSIDs and passphrases are invented.
# The QR encoder below is the local generator; quirc in the C test checks it.
import os
import struct
import subprocess
import sys
import tempfile

SBGGR8 = 0x31384142
SBGGR10 = 0x30314742
SBGGR12 = 0x32314742
SBGGR16 = 0x32525942

SSID = "ProbeNetz"
PASS = "probepass"
WIFI = "WIFI:T:WPA2;S:ProbeNetz;P:probepass;H:false;;"
FOREIGN = "HALLO SONDE"

# GF(256), polynomial 0x11d.
EXP = [0] * 512
LOG = [0] * 256
_x = 1
for _i in range(255):
    EXP[_i] = _x
    LOG[_x] = _i
    _x <<= 1
    if _x & 0x100:
        _x ^= 0x11D
for _i in range(255, 512):
    EXP[_i] = EXP[_i - 255]


def gf_mul(a, b):
    if a == 0 or b == 0:
        return 0
    return EXP[LOG[a] + LOG[b]]


def poly_mul(p, q):
    r = [0] * (len(p) + len(q) - 1)
    for i, a in enumerate(p):
        for j, b in enumerate(q):
            r[i + j] ^= gf_mul(a, b)
    return r


def rs_generator(nsym):
    g = [1]
    for i in range(nsym):
        g = poly_mul(g, [1, EXP[i]])
    return g


def rs_encode(data, nsym):
    gen = rs_generator(nsym)
    res = list(data) + [0] * nsym
    for i in range(len(data)):
        coef = res[i]
        if coef:
            for j in range(len(gen)):
                res[i + j] ^= gf_mul(gen[j], coef)
    return res[len(data):]


def bits_of(value, n):
    return [((value >> i) & 1) for i in range(n - 1, -1, -1)]


def data_codewords(payload, ndata):
    bits = bits_of(0x4, 4) + bits_of(len(payload), 8)
    for b in payload:
        bits += bits_of(b, 8)
    spare = ndata * 8 - len(bits)
    bits += [0] * min(4, max(0, spare))
    while len(bits) % 8:
        bits.append(0)
    out = []
    for i in range(0, len(bits), 8):
        v = 0
        for bit in bits[i:i + 8]:
            v = (v << 1) | bit
        out.append(v)
    pad = 0xEC
    while len(out) < ndata:
        out.append(pad)
        pad ^= 0xFD
    if len(out) != ndata:
        raise RuntimeError("data codewords do not fit")
    return out


def format_bits(mask):
    # Level M is format value 0.
    data = mask & 7
    rem = data
    for _ in range(10):
        rem = (rem << 1) ^ ((rem >> 9) * 0x537)
    bits = ((data << 10) | rem) ^ 0x5412
    if bits >> 15:
        raise RuntimeError("format bits do not fit")
    return bits


def make_matrix(payload):
    # Version 5, ECC M: 37 modules, 2 blocks of 43 data + 24 ECC, 7 remainder bits.
    size = 37
    ndata = 86
    blocks = 2
    data_per = 43
    ecc_per = 24
    data = data_codewords(payload.encode("ascii"), ndata)
    parts = [data[i * data_per:(i + 1) * data_per] for i in range(blocks)]
    ecc = [rs_encode(part, ecc_per) for part in parts]
    codewords = []
    for i in range(data_per):
        for part in parts:
            codewords.append(part[i])
    for i in range(ecc_per):
        for part in ecc:
            codewords.append(part[i])
    if len(codewords) != 134:
        raise RuntimeError("codeword count")

    module = [[0] * size for _ in range(size)]
    function = [[0] * size for _ in range(size)]

    def paint(x, y, color):
        if 0 <= x < size and 0 <= y < size:
            module[y][x] = 1 if color else 0
            function[y][x] = 1

    def finder(ox, oy):
        for dy in range(-1, 8):
            for dx in range(-1, 8):
                x, y = ox + dx, oy + dy
                if not (0 <= x < size and 0 <= y < size):
                    continue
                if 0 <= dx <= 6 and 0 <= dy <= 6:
                    on = dx in (0, 6) or dy in (0, 6) or (2 <= dx <= 4 and 2 <= dy <= 4)
                else:
                    on = False
                paint(x, y, on)

    finder(0, 0)
    finder(size - 7, 0)
    finder(0, size - 7)

    def alignment(cx, cy):
        for dy in range(-2, 3):
            for dx in range(-2, 3):
                if function[cy + dy][cx + dx]:
                    return
        for dy in range(-2, 3):
            for dx in range(-2, 3):
                paint(cx + dx, cy + dy, max(abs(dx), abs(dy)) != 1)

    for cx in (6, 30):
        for cy in (6, 30):
            alignment(cx, cy)

    for i in range(size):
        if not function[6][i]:
            paint(i, 6, i % 2 == 0)
        if not function[i][6]:
            paint(6, i, i % 2 == 0)

    def format_copies():
        first = [(8, i) for i in range(6)]
        first += [(8, 7), (8, 8), (7, 8)]
        first += [(14 - i, 8) for i in range(9, 15)]
        second = [(size - 1 - i, 8) for i in range(8)]
        second += [(8, size - 15 + i) for i in range(8, 15)]
        if len(first) != 15 or len(second) != 15:
            raise RuntimeError("format positions")
        return first, second

    fmt = format_bits(0)
    copy_a, copy_b = format_copies()
    for pos in copy_a + copy_b:
        paint(*pos, 0)
    paint(8, size - 8, 1)

    bits = []
    for word in codewords:
        bits += bits_of(word, 8)
    bits += [0] * 7
    bi = 0
    free = 0
    right = size - 1
    while right > 0:
        if right == 6:
            right -= 1
        upward = ((right + 1) & 2) == 0
        ys = range(size - 1, -1, -1) if upward else range(size)
        for y in ys:
            for dx in (0, -1):
                x = right + dx
                if function[y][x]:
                    continue
                free += 1
                if bi < len(bits):
                    module[y][x] = bits[bi]
                    bi += 1
        right -= 2
    if bi != len(bits) or free != len(bits):
        raise RuntimeError("placement %d bits into %d modules" % (bi, free))

    # Mask 0. Function modules, including format placeholders, stay put.
    for y in range(size):
        for x in range(size):
            if function[y][x]:
                continue
            if (x + y) % 2 == 0:
                module[y][x] ^= 1
    for i, (x, y) in enumerate(copy_a):
        module[y][x] = (fmt >> i) & 1
    for i, (x, y) in enumerate(copy_b):
        module[y][x] = (fmt >> i) & 1
    return module


def render(matrix, scale, quiet):
    n = len(matrix)
    span = n + quiet * 2
    w = span * scale
    h = span * scale
    img = [bytearray([255]) * w for _ in range(h)]
    for y in range(n):
        for x in range(n):
            if not matrix[y][x]:
                continue
            y0 = (y + quiet) * scale
            x0 = (x + quiet) * scale
            for dy in range(scale):
                row = img[y0 + dy]
                for dx in range(scale):
                    row[x0 + dx] = 0
    return img


def rotate(img):
    h = len(img)
    w = len(img[0])
    out = [bytearray(h) for _ in range(w)]
    for y in range(h):
        for x in range(w):
            out[x][h - 1 - y] = img[y][x]
    return out


def skew(img, shear):
    h = len(img)
    w = len(img[0])
    margin = int(shear * (h - 1)) + 2
    nw = w + margin
    out = [bytearray([255]) * nw for _ in range(h)]
    for y in range(h):
        shift = int(shear * y)
        row = img[y]
        dest = out[y]
        for x in range(w):
            dest[x + shift] = row[x]
    return out


def blur(img):
    h = len(img)
    w = len(img[0])
    out = [bytearray(w) for _ in range(h)]
    for y in range(h):
        for x in range(w):
            s = 0
            n = 0
            for dy in (-1, 0, 1):
                yy = y + dy
                if yy < 0 or yy >= h:
                    continue
                row = img[yy]
                for dx in (-1, 0, 1):
                    xx = x + dx
                    if 0 <= xx < w:
                        s += row[xx]
                        n += 1
            out[y][x] = s // n
    return out


def noise(img, amp, seed):
    h = len(img)
    w = len(img[0])
    state = seed & 0x7FFFFFFF
    out = [bytearray(w) for _ in range(h)]
    for y in range(h):
        row = img[y]
        dest = out[y]
        for x in range(w):
            state = (1103515245 * state + 12345) & 0x7FFFFFFF
            v = row[x] + (state % (2 * amp + 1)) - amp
            if v < 0:
                v = 0
            if v > 255:
                v = 255
            dest[x] = v
    return out


def darken(img):
    h = len(img)
    w = len(img[0])
    out = [bytearray(w) for _ in range(h)]
    for y in range(h):
        row = img[y]
        dest = out[y]
        for x in range(w):
            dest[x] = 24 + row[x] * 96 // 255
    return out


def pad(img):
    h = len(img)
    w = len(img[0])
    nw = (w + 3) & ~3
    nh = h + (h & 1)
    if nw == w and nh == h:
        return img
    out = [bytearray([255]) * nw for _ in range(nh)]
    for y in range(h):
        out[y][:w] = img[y]
    return out


def pack(img, fourcc):
    h = len(img)
    w = len(img[0])
    if fourcc == SBGGR8:
        stride = w
        raw = bytearray(stride * h)
        for y in range(h):
            raw[y * stride:(y + 1) * stride] = img[y]
        return stride, raw
    if fourcc == SBGGR16:
        stride = w * 2
        raw = bytearray(stride * h)
        for y in range(h):
            row = img[y]
            o = y * stride
            for x in range(w):
                raw[o + x * 2 + 1] = row[x]
        return stride, raw
    if fourcc == SBGGR10:
        stride = ((w * 5) // 4 + 15) & ~15
        raw = bytearray(stride * h)
        for y in range(h):
            row = img[y]
            for x0 in range(0, w, 4):
                vals = []
                for k in range(4):
                    x = x0 + k
                    vals.append((row[x] if x < w else 0) << 2)
                o = y * stride + (x0 // 4) * 5
                low = 0
                for k in range(4):
                    raw[o + k] = (vals[k] >> 2) & 255
                    low |= (vals[k] & 3) << (2 * k)
                raw[o + 4] = low
        return stride, raw
    if fourcc == SBGGR12:
        stride = ((w * 3) // 2 + 15) & ~15
        raw = bytearray(stride * h)
        for y in range(h):
            row = img[y]
            for x0 in range(0, w, 2):
                p0 = (row[x0] if x0 < w else 0) << 4
                p1 = (row[x0 + 1] if x0 + 1 < w else 0) << 4
                o = y * stride + (x0 // 2) * 3
                raw[o] = (p0 >> 4) & 255
                raw[o + 1] = (p1 >> 4) & 255
                raw[o + 2] = (p0 & 15) | ((p1 & 15) << 4)
        return stride, raw
    raise RuntimeError("fourcc")


def write_case(path, img, fourcc, kind, ssid, password):
    img = pad(img)
    stride, raw = pack(img, fourcc)
    ssid_b = ssid.encode("ascii")
    pass_b = password.encode("ascii")
    if len(ssid_b) > 32 or len(pass_b) > 63:
        raise RuntimeError("credential length")
    hdr = struct.pack(
        "<4sIIIII33s64s",
        b"QRF1",
        fourcc,
        len(img[0]),
        len(img),
        stride,
        kind,
        ssid_b.ljust(33, b"\0"),
        pass_b.ljust(64, b"\0"),
    )
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(raw)


def main():
    if len(sys.argv) != 2:
        print("usage: qr_frame.py build/qr-frame-test", file=sys.stderr)
        return 2
    binary = sys.argv[1]
    matrix = make_matrix(WIFI)
    foreign = make_matrix(FOREIGN)
    base = render(matrix, 10, 4)
    other = render(foreign, 10, 4)
    blank = [bytearray([240]) * 320 + bytearray([20]) * 4 for _ in range(240)]
    cases = [
        ("straight-sbggr8", base, SBGGR8, 1),
        ("straight-sbggr10", base, SBGGR10, 1),
        ("straight-sbggr12", base, SBGGR12, 1),
        ("mirrored-sbggr12", [row[::-1] for row in base], SBGGR12, 1),
        ("straight-sbggr16", base, SBGGR16, 1),
        ("rotated-sbggr10", rotate(base), SBGGR10, 1),
        ("skewed-sbggr10", skew(base, 0.08), SBGGR10, 1),
        ("blurry-sbggr10", blur(base), SBGGR10, 1),
        ("noisy-sbggr10", noise(base, 8, 7), SBGGR10, 1),
        ("dark-sbggr10", darken(base), SBGGR10, 1),
        ("no-qr-sbggr10", blank, SBGGR10, 2),
        ("foreign-sbggr10", other, SBGGR10, 3),
    ]
    failed = 0
    shown_mem = False
    with tempfile.TemporaryDirectory(prefix="qr-frame-") as tmp:
        for name, img, fourcc, kind in cases:
            path = os.path.join(tmp, name + ".qrf")
            ssid = SSID if kind == 1 else ""
            password = PASS if kind == 1 else ""
            write_case(path, img, fourcc, kind, ssid, password)
            proc = subprocess.run([binary, path, name], capture_output=True, text=True)
            text = proc.stdout
            if not shown_mem:
                for line in text.splitlines():
                    if line.startswith("mem "):
                        print(line)
                        shown_mem = True
                        break
            ok = proc.returncode == 0 and "ssid_ok 1" in text and "pass_ok 1" in text
            literal = "?"
            for line in text.splitlines():
                if line.startswith("literal "):
                    literal = line
            print(("ok  " if ok else "FAIL") + " " + name + "  " + literal)
            if not ok:
                failed += 1
                sys.stdout.write(text)
                sys.stderr.write(proc.stderr)
    if failed:
        print("failed %d" % failed)
        return 1
    print("all %d cases passed" % len(cases))
    return 0


if __name__ == "__main__":
    sys.exit(main())
