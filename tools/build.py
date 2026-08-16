"""使用当前平台的 CMake/Ninja toolchain 构建 realtime PRT renderer。"""

from __future__ import annotations

import argparse

from _tooling import PROJECT_ROOT, build_directory, native_build_tools, renderer_executable, run


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="构建 realtime PRT renderer")
    parser.add_argument("--renderer", choices=("all", "phong", "pbr"), default="all", type=str.lower)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    tools = native_build_tools()
    environment = tools["environment"]
    build_path = build_directory()
    run(
        [
            tools["cmake"],
            "-S",
            PROJECT_ROOT,
            "-B",
            build_path,
            "-G",
            "Ninja",
            f"-DCMAKE_MAKE_PROGRAM={tools['ninja']}",
            "-DCMAKE_BUILD_TYPE=Release",
        ],
        env=environment,
    )
    run([tools["cmake"], "--build", build_path, "--config", "Release"], env=environment)
    executable = renderer_executable()
    if not executable.is_file():
        raise SystemExit(f"构建完成但未找到 {executable.name}")
    print(
        f"Renderer={args.renderer.upper()} "
        f"Executable=bin/getting_started/{executable.name}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
