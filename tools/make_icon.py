#!/usr/bin/env python3
"""Generate src/app.ico (mirrors Classify() in src/icon.cpp). Stdlib only."""
import math, struct, zlib, os

DISC = (214, 48, 49)
SS = 4
BMP_SIZES = [16, 20, 24, 32, 40, 48, 64]
PNG_SIZE = 256


def seg_dist(px, py, ax, ay, bx, by):
    vx, vy, wx, wy = bx - ax, by - ay, px - ax, py - ay
    t = min(1.0, max(0.0, (wx * vx + wy * vy) / (vx * vx + vy * vy)))
    dx, dy = px - (ax + t * vx), py - (ay + t * vy)
    return math.sqrt(dx * dx + dy * dy)


def classify(u, v):
    du, dv = u - 0.5, v - 0.5
    if du * du + dv * dv > 0.25:
        return 0
    if seg_dist(u, v, 0.5, 0.30, 0.5, 0.47) < 0.105:
        return 2
    if v >= 0.47:
        r = math.sqrt((u - 0.5) ** 2 + (v - 0.47) ** 2)
        if abs(r - 0.19) < 0.028:
            return 2
    if abs(u - 0.31) < 0.028 and 0.40 < v < 0.47:
        return 2
    if abs(u - 0.69) < 0.028 and 0.40 < v < 0.47:
        return 2
    if abs(u - 0.5) < 0.028 and 0.66 < v < 0.77:
        return 2
    if abs(u - 0.5) < 0.13 and abs(v - 0.775) < 0.028:
        return 2
    return 1


def render(size):
    """Returns list of rows (top-down) of (r,g,b,a) bytes tuples."""
    rows = []
    total = float(SS * SS)
    for y in range(size):
        row = []
        for x in range(size):
            nd = ng = 0
            for sy in range(SS):
                for sx in range(SS):
                    c = classify((x + (sx + 0.5) / SS) / size, (y + (sy + 0.5) / SS) / size)
                    if c == 1:
                        nd += 1
                    elif c == 2:
                        ng += 1
            if nd + ng == 0:
                row.append((0, 0, 0, 0))
                continue
            a = (nd + ng) / total
            wg = ng / float(nd + ng)
            r, g, b = (int(DISC[i] * (1 - wg) + 255 * wg + 0.5) for i in range(3))
            row.append((r, g, b, int(a * 255 + 0.5)))
        rows.append(row)
    return rows


def bmp_entry(size):
    rows = render(size)
    hdr = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pix = bytearray()
    for row in reversed(rows):  # bottom-up
        for r, g, b, a in row:
            pix += bytes((b, g, r, a))
    stride = ((size + 31) // 32) * 4
    mask = bytes(stride * size)
    return hdr + bytes(pix) + mask


def png_bytes(size):
    rows = render(size)
    raw = bytearray()
    for row in rows:
        raw.append(0)
        for r, g, b, a in row:
            raw += bytes((r, g, b, a))

    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)

    return (b'\x89PNG\r\n\x1a\n'
            + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(bytes(raw), 9))
            + chunk(b'IEND', b''))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, '..', 'src', 'app.ico')
    images = [(s, bmp_entry(s)) for s in BMP_SIZES] + [(PNG_SIZE, png_bytes(PNG_SIZE))]
    data = struct.pack('<HHH', 0, 1, len(images))
    offset = 6 + 16 * len(images)
    body = b''
    for s, img in images:
        wb = 0 if s >= 256 else s
        data += struct.pack('<BBBBHHII', wb, wb, 0, 0, 1, 32, len(img), offset)
        offset += len(img)
        body += img
    with open(out, 'wb') as f:
        f.write(data + body)
    print('wrote', os.path.normpath(out), len(data + body), 'bytes')


if __name__ == '__main__':
    main()
