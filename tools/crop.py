"""裁剪 PNG 的一个矩形区域并放大，用于本地检查局部渲染细节。"""
from __future__ import annotations
import struct, sys, zlib
from pathlib import Path


def read_png(path):
    data = Path(path).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos = 8
    w = h = bitd = ct = 0
    idat = b""
    while pos < len(data):
        ln = struct.unpack(">I", data[pos:pos+4])[0]
        typ = data[pos+4:pos+8]
        payload = data[pos+8:pos+8+ln]
        if typ == b"IHDR":
            w, h, bitd, ct = struct.unpack(">IIBB", payload[:10])
        elif typ == b"IDAT":
            idat += payload
        elif typ == b"IEND":
            break
        pos += 12 + ln
    raw = zlib.decompress(idat)
    assert ct == 2 and bitd == 8, (ct, bitd)
    stride = w * 3
    out = bytearray(w * h * 3)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]; p += 1
        line = bytearray(raw[p:p+stride]); p += stride
        if f == 1:
            for i in range(3, stride):
                line[i] = (line[i] + line[i-3]) & 255
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                a = line[i-3] if i >= 3 else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i-3] if i >= 3 else 0
                b = prev[i]
                c = prev[i-3] if i >= 3 else 0
                pp = a + b - c
                pa, pb, pc = abs(pp-a), abs(pp-b), abs(pp-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        out[y*stride:(y+1)*stride] = line
        prev = line
    return w, h, out


def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y*w*3:(y+1)*w*3])
    comp = zlib.compress(bytes(raw), 9)
    def chunk(t, p):
        return struct.pack(">I", len(p)) + t + p + struct.pack(">I", zlib.crc32(t+p) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", comp)
    png += chunk(b"IEND", b"")
    Path(path).write_bytes(png)


if __name__ == "__main__":
    src, x0, y0, cw, ch = sys.argv[1], *map(int, sys.argv[2:6])
    zoom = int(sys.argv[6]) if len(sys.argv) > 6 else 3
    w, h, rgb = read_png(src)
    crop = bytearray(cw * ch * 3)
    for y in range(ch):
        for x in range(cw):
            sx, sy = min(w-1, x0+x), min(h-1, y0+y)
            crop[(y*cw+x)*3:(y*cw+x)*3+3] = rgb[(sy*w+sx)*3:(sy*w+sx)*3+3]
    zw, zh = cw*zoom, ch*zoom
    big = bytearray(zw*zh*3)
    for y in range(zh):
        for x in range(zw):
            sx, sy = x//zoom, y//zoom
            big[(y*zw+x)*3:(y*zw+x)*3+3] = crop[(sy*cw+sx)*3:(sy*cw+sx)*3+3]
    out = src.replace(".png", f"_crop.png")
    write_png(out, zw, zh, big)
    print("wrote", out, zw, zh)
