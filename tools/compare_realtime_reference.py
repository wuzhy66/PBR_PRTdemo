"""对比 realtime one-shot export 与 offline reference，输出 per-channel 误差与区域分布。

用法:
    python tools/compare_realtime_reference.py --rt eval-out/cases/spec --ref eval-ref-full
        --rt 下取 realtime.png / indirect-linear.pfm
        --ref 下取 reference.png / indirect.pfm / direct.pfm
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

import numpy as np


def read_png_rgb(path: Path) -> np.ndarray:
    """读取 PNG 为 float[0,1] RGB array，保持 top-down（row 0 = 图像顶部）。"""
    try:
        import PIL.Image
    except ImportError:
        sys.exit("需要 Pillow：pip install pillow")
    img = PIL.Image.open(path).convert("RGB")
    return np.asarray(img, dtype=np.float32) / 255.0


def read_pfm(path: Path) -> np.ndarray:
    """读取 little-endian RGB PFM，返回 top-down float32 (H,W,3)。"""
    with open(path, "rb") as f:
        f.readline()
        w, h = (int(v) for v in f.readline().decode().split())
        scale = float(f.readline().decode())
        data = f.read(w * h * 3 * 4)
    if len(data) != w * h * 3 * 4:
        sys.exit(f"{path}: PFM 数据长度不符")
    arr = np.frombuffer(data, dtype=np.float32).reshape(h, w, 3)
    if scale < 0:
        return arr  # top-down：文件第一行 = 图像顶部
    return arr[::-1]  # bottom-up：翻转


def stats(a: np.ndarray, b: np.ndarray, label: str) -> None:
    mae = np.abs(a - b).mean(axis=(0, 1))
    rmse = np.sqrt(((a - b) ** 2).mean(axis=(0, 1)))
    print(f"{label}: MAE=[{mae[0]:.5f},{mae[1]:.5f},{mae[2]:.5f}] "
          f"RMSE=[{rmse[0]:.5f},{rmse[1]:.5f},{rmse[2]:.5f}] "
          f"ref_mean=[{b.mean(axis=(0,1))[0]:.4f},{b.mean(axis=(0,1))[1]:.4f},{b.mean(axis=(0,1))[2]:.4f}]")


def region_stats(a: np.ndarray, b: np.ndarray, name: str) -> None:
    """按图像区域报告 per-channel MAE，定位误差来源。"""
    H, W, _ = a.shape
    regions = {
        "top(绿墙/上墙)": (0, H // 3),
        "middle(视平线/cube)": (H // 3, 2 * H // 3),
        "bottom(地面)": (2 * H // 3, H),
        "left": (0, H, 0, W // 2),
        "right": (0, H, W // 2, W),
    }
    print(f"--- {name} 区域 MAE (R,G,B) ---")
    for rname, bounds in regions.items():
        if len(bounds) == 2:
            sl = (slice(bounds[0], bounds[1]), slice(None), slice(None))
        else:
            sl = (slice(bounds[0], bounds[1]), slice(bounds[2], bounds[3]), slice(None))
        mae = np.abs(a[sl] - b[sl]).mean(axis=(0, 1))
        print(f"  {rname:18s}: [{mae[0]:.5f},{mae[1]:.5f},{mae[2]:.5f}]")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rt", required=True)
    ap.add_argument("--ref", required=True)
    args = ap.parse_args()

    rt = Path(args.rt)
    ref = Path(args.ref)

    rt_png = read_png_rgb(rt / "realtime.png")
    ref_png = read_png_rgb(ref / "reference.png")
    rt_ind = read_pfm(rt / "indirect-linear.pfm")
    ref_ind = read_pfm(ref / "indirect.pfm")

    print(f"shapes: png {rt_png.shape} indirect {rt_ind.shape}")
    stats(rt_png, ref_png, "combined (tone-mapped PNG)")
    stats(rt_ind, ref_ind, "indirect (linear PFM)")

    if (ref / "direct.pfm").exists():
        ref_dir = read_pfm(ref / "direct.pfm")
        # 间接 = combined_linear - direct；realtime 只有 tone-mapped combined，
        # 这里仅报告 reference 的 direct 数值规模供参考。
        print(f"ref direct mean=[{ref_dir.mean(axis=(0,1))[0]:.4f},"
              f"{ref_dir.mean(axis=(0,1))[1]:.4f},{ref_dir.mean(axis=(0,1))[2]:.4f}] "
              f"(linear, 未 tone map)")

    region_stats(rt_png, ref_png, "combined PNG")
    region_stats(rt_ind, ref_ind, "indirect PFM")


if __name__ == "__main__":
    main()
