"""运行一个 one-shot realtime frame export case。

用法:
    python tools/run_case.py --case baseline --light "0,5,0" --intensity "150,150,150" [--camera "0,4.5,8" --yaw -90 --pitch -12 --out DIR]

输出:
    <out>/cases/<case>/realtime.png
    <out>/cases/<case>/indirect-linear.pfm
    <out>/cases/<case>/state.json
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

from _tooling import PROJECT_ROOT, renderer_executable


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="运行 one-shot realtime export case")
    parser.add_argument("--case", required=True, help="case id")
    parser.add_argument("--light", default="0,5,0", help="light position x,y,z")
    parser.add_argument("--intensity", default="150,150,150", help="RGB intensity x,y,z")
    parser.add_argument("--camera", default="0,4.5,8", help="camera position x,y,z")
    parser.add_argument("--yaw", default="-90", help="camera yaw degrees")
    parser.add_argument("--pitch", default="-12", help="camera pitch degrees")
    parser.add_argument("--fov", default="45", help="camera vertical FOV degrees")
    parser.add_argument("--out", default=str(PROJECT_ROOT / "eval-out"), help="output root")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    exe = renderer_executable()
    if not exe.is_file():
        print(f"缺少 executable: {exe}", file=sys.stderr)
        return 1
    out_root = Path(args.out)
    out_root.mkdir(parents=True, exist_ok=True)
    case_dir = out_root / "cases" / args.case
    if case_dir.exists():
        import shutil
        shutil.rmtree(case_dir)

    # One-shot export 需要 working directory 与 shader assets 同目录。
    env = os.environ.copy()
    env.update({
        "PRT_VISUAL_TEST": "1",
        "PRT_RENDERER": "PBR",
        "PRT_TEST_MODE": "combined",
        "PRT_DYNAMIC": "0",
        "PRT_DIRECT_SHADOW": "1",
        "PRT_PROBE_SHADOW": "1",
        "PRT_BANDS": "3",
        "PRT_TEST_CAMERA_POSITION": args.camera,
        "PRT_TEST_CAMERA_YAW": args.yaw,
        "PRT_TEST_CAMERA_PITCH": args.pitch,
        "PRT_TEST_CAMERA_FOV": args.fov,
        "PRT_TEST_LIGHT_POSITION": args.light,
        "PRT_TEST_LIGHT_INTENSITY": args.intensity,
        "PRT_TEST_MATERIAL_METALLIC": "0",
        "PRT_TEST_MATERIAL_ROUGHNESS": "1",
        "PRT_TEST_MATERIAL_IOR": "1.5",
        "PRT_TEST_MATERIAL_AO": "1",
        "PRT_REALTIME_CAPTURE_ONCE": "1",
        "PRT_REALTIME_OUTPUT_ROOT": str(out_root),
        "PRT_REALTIME_CASE_ID": args.case,
    })
    completed = subprocess.run(
        [str(exe), "--renderer", "PBR"],
        cwd=str(exe.parent),
        env=env,
    )
    if completed.returncode != 0:
        print(f"case {args.case} failed: exit code={completed.returncode}", file=sys.stderr)
        return completed.returncode
    for name in ("realtime.png", "indirect-linear.pfm", "state.json"):
        path = case_dir / name
        if not path.is_file():
            print(f"case {args.case} missing output: {name}", file=sys.stderr)
            return 1
    print(f"case {args.case} OK -> {case_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
