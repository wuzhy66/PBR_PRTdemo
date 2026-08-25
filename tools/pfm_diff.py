"""比较两个 PFM 的差异（RMSE / max），用于量化 GI 采样收敛。"""
from __future__ import annotations
import struct, sys


def read_pfm(path):
    with open(path, "rb") as f:
        assert f.readline().strip() == b"PF"
        w, h = map(int, f.readline().split())
        scale = float(f.readline().strip())
        data = f.read(w * h * 3 * 4)
    fmt = "<" if scale < 0 else ">"
    return w, h, struct.unpack(fmt + "f" * (w * h * 3), data)


if __name__ == "__main__":
    _, _, a = read_pfm(sys.argv[1])
    _, _, b = read_pfm(sys.argv[2])
    n = min(len(a), len(b))
    se = 0.0
    mx = 0.0
    sa = 0.0
    for i in range(n):
        d = a[i] - b[i]
        se += d * d
        mx = max(mx, abs(d))
        sa += a[i]
    rmse = (se / n) ** 0.5
    print(f"RMSE={rmse:.5f} maxdiff={mx:.5f} meanA={sa/n:.5f} rel={rmse/(sa/n+1e-9)*100:.2f}%")
