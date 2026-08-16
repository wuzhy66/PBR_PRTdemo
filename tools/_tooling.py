"""Realtime repository 的 Windows/Linux build/tool discovery helpers。"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[1]
IS_WINDOWS = os.name == "nt"


def fail(message: str) -> SystemExit:
    return SystemExit(message)


def find_visual_studio() -> Path:
    command = shutil.which("vswhere.exe")
    if command is None:
        program_files_x86 = os.environ.get("ProgramFiles(x86)")
        if program_files_x86:
            candidate = Path(program_files_x86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
            if candidate.is_file():
                command = str(candidate)
    if command is None:
        raise fail("找不到 vswhere.exe；请安装 Visual Studio Installer。")
    result = subprocess.run(
        [
            command,
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    if not lines:
        raise fail("未找到带 C++ x64 toolset 的 Visual Studio。")
    return Path(lines[0])


def visual_studio_tools() -> dict[str, Path]:
    root = find_visual_studio()
    tools = {
        "vcvars": root / "VC" / "Auxiliary" / "Build" / "vcvars64.bat",
        "cmake": root / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe",
        "ctest": root / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "ctest.exe",
        "ninja": root / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "Ninja" / "ninja.exe",
    }
    missing = [name for name, path in tools.items() if not path.is_file()]
    if missing:
        raise fail("缺少 Visual Studio build dependency：" + ", ".join(missing))
    return tools


def command_path(name: str) -> Path:
    command = shutil.which(name)
    if command is None:
        raise fail(f"找不到 build dependency：{name}")
    return Path(command)


def native_build_tools() -> dict[str, Path | dict[str, str]]:
    """返回当前平台的 CMake/Ninja toolchain 与已配置环境。"""

    if IS_WINDOWS:
        tools = visual_studio_tools()
        return {
            "cmake": tools["cmake"],
            "ctest": tools["ctest"],
            "ninja": tools["ninja"],
            "environment": developer_environment(tools["vcvars"]),
        }

    if os.name != "posix":
        raise fail(f"不支持的 build platform：{os.name}")
    command_path("c++")
    return {
        "cmake": command_path("cmake"),
        "ctest": command_path("ctest"),
        "ninja": command_path("ninja"),
        "environment": os.environ.copy(),
    }


def build_directory() -> Path:
    return PROJECT_ROOT / (
        "build-auto-vs2022-ninja" if IS_WINDOWS else "build-auto-linux-ninja"
    )


def executable_name(stem: str) -> str:
    return stem + (".exe" if IS_WINDOWS else "")


def renderer_executable() -> Path:
    return PROJECT_ROOT / "bin" / "getting_started" / executable_name("PRTdemo")


def developer_environment(vcvars: Path) -> dict[str, str]:
    command = f'call "{vcvars}" >nul && set'
    result = subprocess.run(
        command,
        shell=True,
        check=True,
        capture_output=True,
        text=True,
        encoding=os.device_encoding(1) or "utf-8",
        errors="replace",
    )
    environment = os.environ.copy()
    for line in result.stdout.splitlines():
        if "=" in line and not line.startswith("="):
            key, value = line.split("=", 1)
            environment[key] = value
    return environment


def run(command: list[str | Path], *, cwd: Path = PROJECT_ROOT, env: dict[str, str] | None = None) -> None:
    completed = subprocess.run([str(value) for value in command], cwd=cwd, env=env)
    if completed.returncode != 0:
        raise fail(f"命令执行失败，exit code={completed.returncode}：{command[0]}")
