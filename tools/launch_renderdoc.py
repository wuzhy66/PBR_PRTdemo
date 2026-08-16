"""Launch PRTdemo through renderdoccmd and enable F6 frame capture。"""

from __future__ import annotations

import argparse
import csv
import os
import shutil
import subprocess
import sys
import time
from io import StringIO
from pathlib import Path

from _tooling import IS_WINDOWS, PROJECT_ROOT, renderer_executable, run


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="通过 RenderDoc 启动 realtime renderer")
    parser.add_argument("--renderer", choices=("pbr", "phong"), default="pbr", type=str.lower)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--renderdoc-cmd", type=Path)
    parser.add_argument("--capture-directory", type=Path)
    return parser.parse_args()


def find_renderdoc(explicit: Path | None) -> Path:
    if explicit is not None and explicit.is_file():
        return explicit.resolve()
    command_name = "renderdoccmd.exe" if IS_WINDOWS else "renderdoccmd"
    command = shutil.which(command_name)
    if command:
        return Path(command)
    program_files = os.environ.get("ProgramFiles") if IS_WINDOWS else None
    if program_files is not None:
        candidate = Path(program_files) / "RenderDoc" / "renderdoccmd.exe"
        if candidate.is_file():
            return candidate
    raise SystemExit(f"找不到 {command_name}；请安装 RenderDoc 或使用 --renderdoc-cmd 指定路径。")


def process_ids() -> set[int]:
    ids: set[int] = set()
    if IS_WINDOWS:
        result = subprocess.run(
            ["tasklist", "/FI", "IMAGENAME eq PRTdemo.exe", "/FO", "CSV", "/NH"],
            capture_output=True,
            text=True,
            errors="replace",
        )
        for row in csv.reader(StringIO(result.stdout)):
            if len(row) < 2 or row[0].lower() != "prtdemo.exe":
                continue
            try:
                ids.add(int(row[1]))
            except ValueError:
                pass
        return ids

    proc_root = Path("/proc")
    if not proc_root.is_dir():
        return ids
    for entry in proc_root.iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if (entry / "comm").read_text(encoding="utf-8").strip() == "PRTdemo":
                ids.add(int(entry.name))
        except (OSError, ValueError):
            pass
    return ids


def main() -> int:
    args = parse_args()
    if not args.skip_build:
        run([sys.executable, PROJECT_ROOT / "tools" / "build.py", "--renderer", args.renderer])
    executable = renderer_executable()
    if not executable.is_file():
        raise SystemExit(f"找不到 {executable.relative_to(PROJECT_ROOT).as_posix()}")
    renderdoc = find_renderdoc(args.renderdoc_cmd)
    capture_directory = (
        args.capture_directory.resolve()
        if args.capture_directory is not None
        else PROJECT_ROOT / "captures" / "renderdoc"
    )
    capture_directory.mkdir(parents=True, exist_ok=True)
    before = process_ids()
    completed = subprocess.run(
        [
            str(renderdoc),
            "capture",
            "--working-dir",
            str(executable.parent),
            "--capture-file",
            str(capture_directory / "PRTdemo"),
            str(executable),
            "--renderer",
            args.renderer,
        ],
        cwd=PROJECT_ROOT,
    )
    launched: set[int] = set()
    for _ in range(20):
        launched = process_ids() - before
        if launched:
            break
        time.sleep(0.1)
    if not launched:
        raise SystemExit(f"RenderDoc 未能启动 PRTdemo，result={completed.returncode}")
    print(f"RenderDoc target ident={completed.returncode}；process ID={min(launched)}；按 F6 抓帧。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
