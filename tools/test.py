"""Build and run realtime repository regression tests。"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys

from _tooling import PROJECT_ROOT, build_directory, native_build_tools, run


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="运行 realtime regression tests")
    parser.add_argument("--skip-build", action="store_true")
    return parser.parse_args()


def validate_contract() -> None:
    path = PROJECT_ROOT / "realtime-render-contract.json"
    if not path.is_file():
        raise SystemExit("缺少 realtime-render-contract.json")
    contract = json.loads(path.read_text(encoding="utf-8-sig"))
    checks = (
        contract.get("contractId") == "prt-realtime-render-v3",
        contract["camera"]["width"] == 800,
        contract["camera"]["height"] == 600,
        contract["camera"]["viewport"] == [0, 0, 800, 600],
        contract["camera"]["ssaaRasterViewport"] == [0, 0, 1600, 1200],
        contract["camera"]["verticalFovDegrees"] == 45,
        contract["light"]["defaultIntensity"] == [150.0, 150.0, 150.0],
        contract["light"]["intensityRange"]["minimum"] == [0.0, 0.0, 0.0],
        contract["light"]["intensityRange"]["maximum"] == [500.0, 500.0, 500.0],
        contract["light"]["interactiveStep"] == [10.0, 10.0, 10.0],
        contract["output"]["realtime"]["path"] == "cases/<case-id>/realtime.png",
        contract["material"] == {"metallic": 0.0, "roughness": 1.0, "ior": 1.5, "ao": 1.0},
        contract["lighting"]["indirectBounces"] == 1,
    )
    if not all(checks):
        raise SystemExit("realtime-render-contract.json 与 v3 evaluation protocol 不一致。")


def main() -> int:
    args = parse_args()
    if not args.skip_build:
        run([sys.executable, PROJECT_ROOT / "tools" / "build.py", "--renderer", "pbr"])
    validate_contract()
    tools = native_build_tools()
    build_path = build_directory()
    if not build_path.is_dir():
        raise SystemExit(f"缺少 {build_path.name}；请先运行 tools/build.py")
    completed = subprocess.run(
        [str(tools["ctest"]), "--test-dir", str(build_path), "--output-on-failure"],
        cwd=PROJECT_ROOT,
    )
    if completed.returncode != 0:
        raise SystemExit(f"CTest 失败，exit code={completed.returncode}")
    print("PASS：build、numerics、timing、render-state capture 与 public render contract 均有效。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
