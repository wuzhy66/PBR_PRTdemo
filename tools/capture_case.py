"""开发用 one-shot 捕获 helper：设置 automation ABI 环境变量并运行一次 export。

仅用于本地检查渲染效果，不属于 render contract 的一部分。
"""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

from _tooling import PROJECT_ROOT, renderer_executable


def capture(case_id: str, cam_pos: str, yaw: str, pitch: str,
            light_pos: str, light_int: str, out_root: Path,
            fov: str = "45", mode: str = "combined") -> int:
    env = os.environ.copy()
    env.update({
        "PRT_VISUAL_TEST": "1",
        "PRT_RENDERER": "PBR",
        "PRT_TEST_MODE": mode,
        "PRT_DYNAMIC": "0",
        "PRT_DIRECT_SHADOW": "1",
        "PRT_PROBE_SHADOW": "1",
        "PRT_BANDS": "3",
        "PRT_TEST_CAMERA_POSITION": cam_pos,
        "PRT_TEST_CAMERA_YAW": yaw,
        "PRT_TEST_CAMERA_PITCH": pitch,
        "PRT_TEST_CAMERA_FOV": fov,
        "PRT_TEST_LIGHT_POSITION": light_pos,
        "PRT_TEST_LIGHT_INTENSITY": light_int,
        "PRT_TEST_MATERIAL_METALLIC": "0",
        "PRT_TEST_MATERIAL_ROUGHNESS": "1",
        "PRT_TEST_MATERIAL_IOR": "1.5",
        "PRT_TEST_MATERIAL_AO": "1",
        "PRT_REALTIME_CAPTURE_ONCE": "1",
        "PRT_REALTIME_OUTPUT_ROOT": str(out_root),
        "PRT_REALTIME_CASE_ID": case_id,
    })
    exe = renderer_executable()
    # shader 以相对路径加载，需在 executable 所在目录（shader 已被 copy 到此）运行。
    completed = subprocess.run([str(exe), "--renderer", "PBR"], cwd=exe.parent, env=env)
    return completed.returncode


if __name__ == "__main__":
    # 默认视角：房间中心偏后上方，俯视整个 Cornell-box 式场景
    out = PROJECT_ROOT / "dev-captures"
    args = sys.argv[1:]
    case = args[0] if args else "dev-default"
    cam = args[1] if len(args) > 1 else "0,5,9"
    yaw = args[2] if len(args) > 2 else "-90"
    pitch = args[3] if len(args) > 3 else "-15"
    lpos = args[4] if len(args) > 4 else "0,5,0"
    lint = args[5] if len(args) > 5 else "150,150,150"
    rc = capture(case, cam, yaw, pitch, lpos, lint, out)
    print(f"exit={rc} -> {out / 'cases' / case}")
    raise SystemExit(rc)
