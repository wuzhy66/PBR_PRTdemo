# PBR PRT realtime renderer

这是一个基于 C++、OpenGL 3.3 和 Spherical Harmonics（SH）的 Probe-based realtime Global Illumination renderer。项目在同一个 source tree 和 executable 中保留两种 direct-light BRDF：

- `--renderer pbr`：Cook-Torrance PBR direct-light adapter，也是默认和正式自动化运行模式。
- `--renderer phong`：Phong direct-light adapter，用于交互观察和 compatibility regression。

Scene、Ray/Surfel、Irradiance convolution、SH projection、3D texture 与 reconstruction 由两种模式共享。当前 GI transport 只需要考虑 **one indirect bounce**。

场景墙面和立方体按哑光涂漆 dielectric 建模：`metallic=0`、`roughness=1`、`IOR=1.5`、`AO=1`。Fresnel normal-incidence reflectance 由 IOR 计算，而非直接写死 F0。RGB 墙面 albedo 用于观察 diffuse color bleeding，不额外施加 saturation 或 GI gain。

自动化运行的 scene、material、camera、viewport、light、SSAA 与 output semantics 固定在 [`realtime-render-contract.json`](realtime-render-contract.json)。修改 renderer 时必须保持该 contract；完整兼容要求见 [`AGENTS.md`](AGENTS.md)。

## 环境要求

- Windows 10/11 或 x86-64 Linux；Linux CI/headless 路径已在 Ubuntu 24.04 验证。
- Python 3.10+；当前 Python tools 仅使用 standard library，`requirements.txt` 不包含第三方 package。

可统一执行依赖安装命令（当前不会额外安装 package）：

```text
python -m pip install -r requirements.txt
```
- Windows：Visual Studio 2022 任一 edition，安装 `Desktop development with C++` workload 和 `C++ CMake tools for Windows`。
- Ubuntu 24.04：安装 C++ compiler、CMake、Ninja、GLFW、Assimp、Mesa OpenGL 与 Xvfb：

```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake ninja-build pkg-config \
  libgl1-mesa-dev libgl1-mesa-dri mesa-utils \
  libglfw3-dev libassimp-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxi-dev libxcursor-dev libxxf86vm-dev \
  xvfb python3-venv
```

- Runtime 需要 OpenGL 3.3 Core Profile。可以使用 GPU driver，也可以在没有 GPU、`/dev/dri` 和物理 display 的 Linux 上使用 Mesa llvmpipe + Xvfb。
- RenderDoc 可选，仅在 GPU frame capture 时需要。

仓库包含 GLM、GLAD 及 Windows 所需的 GLFW/Assimp headers/libraries；Linux build 使用上面明确列出的 system GLFW/Assimp/OpenGL packages。Build script 不会联网下载 dependency。

## 快速开始

Windows PowerShell：

```powershell
# 使用 VS2022 bundled CMake/Ninja 构建 Release executable
python .\tools\build.py --renderer pbr

# 启动默认 PBR renderer
.\bin\getting_started\PRTdemo.exe --renderer PBR

# 构建并运行全部无窗口 regression tests
python .\tools\test.py
```

构建 cache 位于 `build-auto-vs2022-ninja/`，executable 固定输出到：

```text
bin/getting_started/PRTdemo.exe
```

Linux shell：

```bash
python3 ./tools/build.py --renderer pbr
./bin/getting_started/PRTdemo --renderer PBR
python3 ./tools/test.py
```

Linux build cache 位于 `build-auto-linux-ninja/`，executable 固定输出到 `bin/getting_started/PRTdemo`。没有 GPU/display 时不要直接启动交互窗口；由 trusted evaluator 使用 Xvfb + llvmpipe 执行 one-shot capture。可先确认 software OpenGL：

```bash
LIBGL_ALWAYS_SOFTWARE=true GALLIUM_DRIVER=llvmpipe \
  xvfb-run -a -s '-screen 0 1600x1200x24' glxinfo -B
```

输出中的 `OpenGL renderer string` 应包含 `llvmpipe`，OpenGL core profile 应不低于 3.3。

程序默认最高 `70 FPS`。控制台每 30 帧输出一次完整 frame 的 FPS、平均 frame time、采样帧数和 frame cap；按 `[`/`]` 后会输出当前 RGB light intensity。

### Renderer 参数

以下写法等价，参数不区分大小写：

```powershell
.\bin\getting_started\PRTdemo.exe --renderer PBR
.\bin\getting_started\PRTdemo.exe --renderer=pbr
```

Linux 仅将 executable path 改为 `./bin/getting_started/PRTdemo`。

不指定 `--renderer` 时默认使用 PBR。也可以用 `PRT_RENDERER=PBR` 设置自动化模式；command-line argument 的优先级高于 environment variable。

## 在 VS2022 中打开

本项目使用 CMake + Ninja，不提供 `.sln`。VS2022 可以直接把 repository 当作 CMake workspace：

1. 打开 VS2022，选择 `File → Open → Folder`。
2. 选择包含本 README 与 `CMakeLists.txt` 的 repository root。
3. 等待 VS2022 完成 CMake configure。
4. 在顶部 configuration 下拉框选择 `VS2022 Ninja Debug` 或 `VS2022 Ninja Release`。
5. 在 startup item/target 下拉框选择 `PRTdemo.exe`。
6. 使用 `Build → Build All` 构建，使用 `Debug → Start Debugging` 启动。

Debug configuration 适合断点和 correctness 调试；需要观察正常 FPS、dynamic light 或性能行为时应使用 Release configuration。

[`CMakePresets.json`](CMakePresets.json) 提供 Debug/Release configure、build 和 test presets。使用 `Developer PowerShell for VS 2022` 时也可以运行：

```powershell
cmake --preset vs2022-ninja-debug
cmake --build --preset vs2022-ninja-debug
ctest --preset vs2022-ninja-debug
```

普通 PowerShell 推荐使用 `tools/build.py` 和 `tools/test.py`，脚本会自动加载 VS2022 x64 developer environment。

Linux 也提供对应 presets：

```bash
cmake --preset linux-ninja-debug
cmake --build --preset linux-ninja-debug
ctest --preset linux-ninja-debug
```

日常 automation 仍推荐 `python3 ./tools/build.py` / `python3 ./tools/test.py`，以使用固定的 `build-auto-linux-ninja/` ABI path。

## 操作方式

| 输入 | 功能 |
|---|---|
| `W` / `A` / `S` / `D` | 移动 camera |
| Mouse | 调整 camera yaw/pitch |
| Mouse wheel | 调整 vertical field of view |
| `Esc` | 切换 mouse capture 与普通 cursor 模式 |
| `Space` | 开关 direct-light shadow |
| `Left Ctrl` | 开关 Probe transport shadow |
| `Tab` | 开关 dynamic point light |
| `F1` | 显示/隐藏 direct lighting |
| `F2` | 显示/隐藏 Probe spheres |
| `F3` | 显示/隐藏 indirect lighting |
| `F5` | 将当前 camera pose、point-light position 与 RGB intensity 记录为 test case |
| `F6` | 程序由 RenderDoc 启动时 capture 当前 GPU frame |
| `←` / `→` | 沿 X 轴以 `0.3` world-unit step 移动 point light |
| `↑` / `↓` | 沿 Z 轴以 `0.3` world-unit step 移动 point light |
| `[` / `]` | 降低/提高 light intensity；PBR 每次等量改变 RGB `10`，范围 `0..500` |
| `2` / `3` / `4` | 切换 SH2 / SH3 / SH4；默认 SH3（9 coefficients） |

`Esc` 切到普通 cursor 模式后，程序暂停处理上述 camera/light/render switch；再次按 `Esc` 恢复 mouse capture。

`1` 当前没有绑定；SH band 切换的实际按键是 `2` / `3` / `4`，与当前 input handler 一致。

## Color pipeline

BRDF、GI、SH reconstruction 和 2x2 SSAA resolve 都在 linear RGB/HDR 中计算。Combined frame 在 resolve 后执行 Reinhard tone mapping，再使用标准 sRGB OETF 做 linear-to-sRGB encoding：

```text
linear direct + linear indirect
    → non-negative clamp
    → deterministic 2x2 SSAA resolve in linear HDR
    → Reinhard tone mapping
    → exact sRGB encoding
    → RGB8 display/output
```

这是 display color management，不是 exposure、gain 或 saturation 调色。若未来改用 `GL_FRAMEBUFFER_SRGB`，必须关闭 shader 侧 encoding，避免 double conversion。

## PRT 数据流

每个 Probe 的 CPU 侧计算流程如下：

```text
Scene triangles
    → deterministic spherical-Fibonacci Ray samples
    → nearest triangle intersection
    → compacted Surfels + original Ray index
    → incoming radiance SH projection
    → analytic Lambert clamped-cosine convolution
    → RGB irradiance-coefficient 3D textures
    → normal-biased trilinear interpolation + SH reconstruction
```

Incoming radiance 使用固定 256-direction spherical-Fibonacci sequence 做 SH projection；未命中的 Ray 视为零 radiance，不能从 `4π/N` 归一化分母中移除。随后按 Lambert clamped-cosine kernel 对各 band 做解析 convolution：

```text
A0 = π
A1 = 2π/3
A2 = π/4
```

这在 public SH3 contract 下直接得到 irradiance coefficients，避免先离散计算每个方向 irradiance、再二次投影的双重 sampling error。对于 constant radiance `L`，reconstruction 应收敛到 `πL`。由于 Surfel 会过滤未命中的 Ray，`surfelRayIndices` 用于保持 Surfel 与原始 direction/SH basis 的映射。Static scene 在初始化时构建 deterministic BVH，并缓存每个 Probe Ray 的 nearest surface hit；dynamic point light 更新只重新计算这些 Surfel 的 source radiance/visibility 和完整 SH coefficient generation，不再分多帧拼接不同 light state。Contract 固定 `roughness=1` 时，indirect specular 使用与 direct path 相同 GGX/Smith/Schlick BRDF 的 deterministic hemisphere integral 所拟合的 split-sum directional albedo，而不是固定 `F0` 的 Lambert lobe。

主要实现位置：

- [`includes/GI/probe.h`](includes/GI/probe.h)
- [`src/getting_started/GIApplication/main.cpp`](src/getting_started/GIApplication/main.cpp)
- [`src/getting_started/GIApplication/light_casters.fs`](src/getting_started/GIApplication/light_casters.fs)
- [`src/getting_started/GIApplication/ssaa_resolve.fs`](src/getting_started/GIApplication/ssaa_resolve.fs)

## 测试

从 repository root 运行：

```powershell
python .\tools\test.py
```

Linux 对应命令是 `python3 ./tools/test.py`。两者会选择各自的 platform build cache，执行相同的 5 个 CTest。

脚本会构建项目并通过 CTest 执行：

- `frame_timing`：frame limiter 与 performance aggregation。
- `realtime_capture`：render-state JSONL schema、deduplication、canonical sort 与 stale output rejection。
- `render_contract`：resolution/viewport、FOV、material、light、SSAA 与 scene constants。
- `prt_numerics_pbr`：PBR irradiance convolution、Ray/Surfel mapping 与 one-bounce receiver behavior。
- `prt_numerics_phong`：共享 PRT transport 的 Phong compatibility regression。

只想重复执行 tests、跳过 build 时：

```powershell
python .\tools\test.py --skip-build
```

这些 tests 不创建 OpenGL window。若修改 scene、camera、material、light、framebuffer、shader、PRT 或 export，还应实际运行一次 renderer 做视觉检查。

## Render-state test case capture

`F5` 只记录状态，不读取 framebuffer，也不生成效果图。采集前应满足：

- 使用 PBR renderer。
- 关闭 dynamic light。
- direct 与 indirect lighting 均开启。
- direct/probe shadow 均开启。
- 隐藏 Probe spheres。
- 等待 Probe coefficients 稳定。

默认写入：

```text
test-set/cases.jsonl
```

也可以在启动前指定其他路径：

```powershell
$env:PRT_TEST_SET_PATH = Join-Path $PWD 'prt-cases.jsonl'
.\bin\getting_started\PRTdemo.exe --renderer PBR
```

Linux 对应写法：

```bash
PRT_TEST_SET_PATH="$PWD/prt-cases.jsonl" ./bin/getting_started/PRTdemo --renderer PBR
```

JSONL 每行只包含 camera position/orientation，以及 point-light position/intensity：

```json
{"camera":{"position":[0.0,4.5,8.0],"yawDegrees":-90.0,"pitchDegrees":-12.0},"light":{"position":[0.0,5.0,0.0],"intensity":[150.0,150.0,150.0]}}
```

Point light 没有 orientation。文件不包含 framebuffer image、ID、wall-clock timestamp 或采集时间字段。只有 camera/light position、camera orientation 与 light intensity 全部相同才视为重复；记录按完整 render state canonical sort，因此不保留相对采集顺序。

## RenderDoc

在带可用 GPU/display 的 Windows 或 Linux workstation 安装 RenderDoc 后，从 repository root 运行：

```powershell
python .\tools\launch_renderdoc.py --renderer pbr
```

```bash
python3 ./tools/launch_renderdoc.py --renderer pbr
```

脚本在 Windows 查找 `renderdoccmd.exe`，在 Linux 查找 `renderdoccmd`；Windows 还会检查默认 `ProgramFiles` 目录。安装在其他位置时：

```powershell
python .\tools\launch_renderdoc.py `
  --renderer pbr `
  --renderdoc-cmd '<path-to-renderdoccmd.exe>'
```

程序输出 `RenderDoc capture: connected` 后，按 `F6` 抓取当前 GPU frame。Capture 默认写入：

```text
captures/renderdoc/
```

如果直接启动 executable 而没有通过 RenderDoc 注入，`F6` 不会抓帧，控制台会明确显示未连接提示。

## 自动化 realtime frame export

One-shot automation 使用固定 ABI。调用方设置以下 environment variables 后启动当前平台的 `PRTdemo --renderer PBR`：

| Variable | 用途 |
|---|---|
| `PRT_VISUAL_TEST=1` | 启用 deterministic automation state |
| `PRT_RENDERER=PBR` | 选择 PBR renderer |
| `PRT_TEST_MODE=combined` | 同时启用 direct/indirect lighting |
| `PRT_DYNAMIC=0` | 使用 static light |
| `PRT_DIRECT_SHADOW=1` | 启用 direct shadow |
| `PRT_PROBE_SHADOW=1` | 启用 Probe shadow |
| `PRT_BANDS=3` | 使用 SH3 |
| `PRT_TEST_CAMERA_POSITION` | camera `x,y,z` |
| `PRT_TEST_CAMERA_YAW` / `PRT_TEST_CAMERA_PITCH` | camera angle，单位 degree |
| `PRT_TEST_CAMERA_FOV` | vertical FOV，contract 固定为 `45` |
| `PRT_TEST_LIGHT_POSITION` | point-light `x,y,z` |
| `PRT_TEST_LIGHT_INTENSITY` | 当前 case 的 RGB intensity，范围 `0..500`；默认 `150,150,150` |
| `PRT_TEST_MATERIAL_METALLIC` | contract 固定为 `0` |
| `PRT_TEST_MATERIAL_ROUGHNESS` | contract 固定为 `1` |
| `PRT_TEST_MATERIAL_IOR` | contract 固定为 `1.5` |
| `PRT_TEST_MATERIAL_AO` | contract 固定为 `1` |
| `PRT_REALTIME_CAPTURE_ONCE=1` | 状态稳定后 capture 一帧并退出 |
| `PRT_REALTIME_OUTPUT_ROOT` | output root |
| `PRT_REALTIME_CASE_ID` | output case ID |

每个 case 只生成：

```text
<output-root>/cases/<case-id>/realtime.png
<output-root>/cases/<case-id>/indirect-linear.pfm
<output-root>/cases/<case-id>/state.json
```

`realtime.png` 是不含 light/Probe visualization overlay 的 `800x600` RGB8 final display image；automation 先将 combined lighting resolve 到 dedicated `800x600 RGB32F` FBO，再由 CPU 执行与 shader 同定义的 Reinhard、exact sRGB 和 nearest RGB8 quantization，不依赖 default back-buffer format 或 dithering。`indirect-linear.pfm` 是 `800x600` RGB32F linear-HDR indirect-only buffer。三份文件先写入同 filesystem 的 hidden temporary case directory，flush/close 成功后再以 directory rename 发布最终 case；程序只在 publish 完成后返回 `0`。

## Repository layout

```text
.
├── AGENTS.md                       # Agent 开发规范与不可破坏 ABI
├── CMakeLists.txt                  # CMake project 与 CTest targets
├── CMakePresets.json               # Windows/Linux Ninja Debug/Release presets
├── realtime-render-contract.json   # Public render contract
├── includes/GI/                    # Probe、Surfel、PRT transport
├── src/getting_started/GIApplication/
│   ├── main.cpp                    # Application、scene、render passes、input
│   ├── light_casters.fs            # Direct PBR/Phong + indirect PRT shading
│   └── ssaa_resolve.fs             # Linear 2x2 resolve + display transform
├── tests/                           # 无窗口 regression tests
└── tools/
    ├── build.py
    ├── test.py
    └── launch_renderdoc.py
```

该 repository 只包含 realtime renderer、render-state capture 和 realtime frame export。它可以独立 build/test/run，不依赖父目录或其他 repository。

## 已知限制

- Windows build 通过 `vswhere` 动态发现任一 VS2022 edition 与 bundled CMake/Ninja；Linux build 使用 PATH 中的 CMake/Ninja/compiler 和 system graphics development packages。
- 无 GPU/headless Linux 可以通过 Mesa llvmpipe + Xvfb 运行 deterministic one-shot evaluation，但该路径只适合 image correctness/模型能力评分，不代表真实 GPU FPS、driver behavior 或 RenderDoc performance profile。
- RenderDoc frame capture 仍应在带真实 GPU 和可用 display server 的 workstation 上进行；llvmpipe 路径不是 GPU profiling substitute。
- Probe/Surfel intersection、source visibility 与 SH projection 主要在 CPU 上计算；增加 Probe、Ray 或 SH band 数会明显增加初始化和动态更新成本。
- SH3 是固定自动化模式；交互切换 SH2/SH4 用于 compatibility/debug，不改变正式 render contract。
- 这是实验性 renderer，resource lifetime、raw pointer 与 OpenGL object ownership 仍有进一步收敛空间。
