"""把 indirect-linear.pfm 转成可视 PNG（用于本地检查 GI 质量），支持曝光缩放。"""
from __future__ import annotations
import struct, sys, zlib
from pathlib import Path


def read_pfm(path):
    with open(path, "rb") as f:
        header = f.readline().strip()
        assert header == b"PF"
        w, h = map(int, f.readline().split())
        scale = float(f.readline().strip())
        data = f.read(w * h * 3 * 4)
    fmt = "<" if scale < 0 else ">"
    vals = struct.unpack(fmt + "f" * (w * h * 3), data)
    return w, h, vals


def write_png(path, w, h, rgb8, flip=True):
    raw = bytearray()
    rows = range(h - 1, -1, -1) if flip else range(h)
    for y in rows:
        raw.append(0)
        raw.extend(rgb8[y * w * 3:(y + 1) * w * 3])
    comp = zlib.compress(bytes(raw), 9)

    def chunk(typ, payload):
        c = struct.pack(">I", len(payload)) + typ + payload
        return c + struct.pack(">I", zlib.crc32(typ + payload) & 0xffffffff)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", comp)
    png += chunk(b"IEND", b"")
    Path(path).write_bytes(png)


def tonemap(v, exposure):
    # Reinhard + gamma，仅用于可视化
    v = max(v, 0.0) * exposure
    v = v / (v + 1.0)
    if v <= 0.0031308:
        s = 12.92 * v
    else:
        s = 1.055 * (v ** (1 / 2.4)) - 0.055
    return int(max(0, min(255, round(s * 255))))


if __name__ == "__main__":
    src = sys.argv[1]
    exposure = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
    w, h, vals = read_pfm(src)
    mx = max(vals)
    print(f"{w}x{h} max={mx:.4f} mean={sum(vals)/len(vals):.4f}")
    rgb8 = bytes(tonemap(v, exposure) for v in vals)
    out = src.replace(".pfm", f"_x{exposure:g}.png")
    write_png(out, w, h, rgb8, flip=True)
    print("wrote", out)
