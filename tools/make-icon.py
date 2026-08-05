#!/usr/bin/env python3
"""assets/app.ico を生成する。

src/appicon.cpp の実行時生成と同じデザイン（角丸の青い四角 + 白いクロップマーク）。
exe に埋め込むことで、エクスプローラーやタスクバーのピン留めでもアイコンが出る。

    python3 tools/make-icon.py
"""

import os
import struct
import zlib

OUT = os.path.join(os.path.dirname(__file__), "..", "assets", "app.ico")
SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]

BLUE = (0, 120, 215)
WHITE = (255, 255, 255)


def render(size):
    """BGRA のピクセル列（トップダウン）を返す。"""
    px = bytearray(size * size * 4)

    s = size / 32.0
    margin = 2.0 * s
    radius = 6.0 * s
    x0, y0 = margin, margin
    x1, y1 = size - margin, size - margin

    def put(x, y, rgb):
        if not (0 <= x < size and 0 <= y < size):
            return
        i = (y * size + x) * 4
        r, g, b = rgb
        px[i + 0] = b
        px[i + 1] = g
        px[i + 2] = r
        px[i + 3] = 255

    def clamp(v, lo, hi):
        return lo if v < lo else (hi if v > hi else v)

    def in_rounded(x, y):
        if x < x0 or x > x1 or y < y0 or y > y1:
            return False
        cx = clamp(x, x0 + radius, x1 - radius)
        cy = clamp(y, y0 + radius, y1 - radius)
        dx, dy = x - cx, y - cy
        return dx * dx + dy * dy <= radius * radius + 0.5

    for y in range(size):
        for x in range(size):
            if in_rounded(x + 0.5, y + 0.5):
                put(x, y, BLUE)

    # 四隅のクロップマーク
    a = int(9 * s)
    b = int(23 * s)
    ln = max(2, int(5 * s))
    th = max(1, int(2 * s))
    for t in range(th):
        for i in range(ln):
            put(a + i, a + t, WHITE); put(a + t, a + i, WHITE)
            put(b - i, a + t, WHITE); put(b - t, a + i, WHITE)
            put(a + i, b - t, WHITE); put(a + t, b - i, WHITE)
            put(b - i, b - t, WHITE); put(b - t, b - i, WHITE)

    return bytes(px)


def png_encode(size, bgra):
    """BGRA -> PNG（256px 用。生データだと ico が肥大するため）"""
    raw = bytearray()
    for y in range(size):
        raw.append(0)  # filter type: None
        row = bgra[y * size * 4:(y + 1) * size * 4]
        for x in range(size):
            b, g, r, al = row[x * 4:x * 4 + 4]
            raw += bytes((r, g, b, al))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
            + chunk(b"IEND", b""))


def dib_encode(size, bgra):
    """BGRA -> ICO 内の BMP 形式（高さ 2 倍のヘッダ + ボトムアップ + AND マスク）"""
    header = struct.pack("<IiiHHIIiiII",
                         40, size, size * 2, 1, 32, 0, size * size * 4, 0, 0, 0, 0)
    body = bytearray()
    for y in range(size - 1, -1, -1):          # ボトムアップ
        body += bgra[y * size * 4:(y + 1) * size * 4]

    # AND マスク（32bpp のアルファを使うので全 0 = 不透明）。行は 4 バイト境界。
    stride = ((size + 31) // 32) * 4
    body += bytes(stride * size)
    return header + bytes(body)


def main():
    os.makedirs(os.path.dirname(OUT), exist_ok=True)

    entries = []
    for size in SIZES:
        bgra = render(size)
        data = png_encode(size, bgra) if size >= 256 else dib_encode(size, bgra)
        entries.append((size, data))

    out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))   # ICONDIR
    offset = 6 + 16 * len(entries)
    for size, data in entries:
        w = 0 if size >= 256 else size                          # 256 は 0 と表現する
        out += struct.pack("<BBBBHHII", w, w, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in entries:
        out += data

    with open(OUT, "wb") as f:
        f.write(out)

    print(f"生成: {os.path.normpath(OUT)}  ({len(out)/1024:.1f} KB, {len(entries)} サイズ)")


if __name__ == "__main__":
    main()
