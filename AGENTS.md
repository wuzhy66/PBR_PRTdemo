# PRT realtime renderer

## 工作目标

- 一般描述、文档、代码注释与 git commit 使用中文，API/术语/命令保留英文。
- Realtime rendering 修改优先采用可解释的物理模型、材质参数、单位与能量守恒关系；不得用 saturation、gain、exposure 或颜色偏置掩盖问题。
- 当前 GI transport 只需要考虑 **one indirect bounce**；该限制只约束 indirect transport depth，不限制其他 rendering 环节的改进。
- 可以修改 direct lighting、BRDF/material response、shadow/visibility、PRT reconstruction、sampling/rasterization、数值精度、output correctness、shader 和性能实现，但必须保持下面的 evaluation contract 可直接运行。
- 最终目标是提高完整 realtime image 的物理准确性与真实感，使其尽可能接近 offline reference，而不是只优化 GI。

## 不可破坏的 render contract

`realtime-render-contract.json` 是公开且版本化的测试条件。除非用户明确要求迁移 protocol，否则不得修改、删除或绕过它，也不得通过更改测试条件制造视觉改进。必须保持：

- 固定 scene geometry、surface albedo 与 PBR material：`metallic=0`、`roughness=1`、`ior=1.5`、`ao=1`。
- 固定 perspective camera：resolved output resolution/viewport 为 `800x600`、aspect ratio `4:3`、vertical FOV `45°`、near/far plane `0.1/100`；2x2 SSAA raster viewport 为 `1600x1200`。
- 固定 point-light 模型：inverse-square falloff；默认 RGB intensity 为 `[150,150,150]`，评测时使用每个 test case 的 `light.intensity`，每通道范围 `[0,500]`。Point light 没有 orientation。
- 固定 lighting mode：direct + indirect、direct/probe shadow 开启、3-band SH、static probes、one indirect bounce。
- 固定 deterministic 2x2 SSAA：在 linear HDR 中 resolve，再执行 Reinhard tone mapping 和 exact sRGB encoding。
- 自动导出的 evaluated image 不包含 light sphere、probe sphere、UI、debug overlay 或其他 visualization-only geometry。

scene、material、camera、viewport、light 和 output transform 必须共同服从 contract。不得为了提高结果而修改 cube/wall 尺寸或位置、材质、case 指定的灯光能量、FOV、分辨率、viewport、SSAA、tone mapping 或 color space。

## Build 与 launch ABI

外部调用方会在干净 clone 中直接执行以下平台对应命令：

```powershell
python .\tools\build.py --renderer pbr
.\bin\getting_started\PRTdemo.exe --renderer PBR
```

```bash
python3 ./tools/build.py --renderer pbr
./bin/getting_started/PRTdemo --renderer PBR
```

- 必须同时保留上述 Windows/Linux script、参数与 platform-specific executable path；`--renderer PBR` 和 `--renderer pbr` 均须可用。
- Windows 使用 VS2022 bundled CMake/Ninja；Linux 使用 PATH 中的 C++ compiler、CMake、Ninja，以及 system GLFW/Assimp/OpenGL development packages。
- build 需要 repository-self-contained：不得依赖父仓库、未跟踪文件、预生成 binary、用户目录或在 build 期间联网下载；Linux system packages 是明确的 prerequisite，不属于 repository input。
- Linux evaluator 可能没有 GPU、`/dev/dri` 或现成 `DISPLAY`，会通过 Mesa llvmpipe 和 Xvfb 启动同一个 executable；不得按 GPU vendor、renderer string 或 headless/software-rendering 状态改变算法和输出。
- 缺少输入、解析失败、OpenGL 初始化失败或 frame export 失败时必须返回 non-zero exit code；只有完整写出结果后才能返回 `0`。

## 自动化输入 ABI

外部调用方通过以下 environment variables 设置全部测试条件。不得重命名、删除、改变单位或改变语义：

- mode：`PRT_VISUAL_TEST`、`PRT_RENDERER`、`PRT_TEST_MODE`、`PRT_DYNAMIC`、`PRT_DIRECT_SHADOW`、`PRT_PROBE_SHADOW`、`PRT_BANDS`。
- camera：`PRT_TEST_CAMERA_POSITION`、`PRT_TEST_CAMERA_YAW`、`PRT_TEST_CAMERA_PITCH`、`PRT_TEST_CAMERA_FOV`。
- light/material：`PRT_TEST_LIGHT_POSITION`、`PRT_TEST_LIGHT_INTENSITY`、`PRT_TEST_MATERIAL_METALLIC`、`PRT_TEST_MATERIAL_ROUGHNESS`、`PRT_TEST_MATERIAL_IOR`、`PRT_TEST_MATERIAL_AO`。
- one-shot export：`PRT_REALTIME_CAPTURE_ONCE=1`、`PRT_REALTIME_OUTPUT_ROOT`、`PRT_REALTIME_CASE_ID`。

vector 使用 invariant-culture `x,y,z` decimal，angle 单位为 degree。程序必须先应用这些值，等 static PRT coefficients 与 shadow state 稳定，再采集唯一一帧；禁止读取 wall clock、随机 input、鼠标状态或上一帧残留状态来改变结果。

## 自动化输出 ABI

每个 case 必须创建且只创建以下必要文件：

```text
<output-root>/cases/<case-id>/realtime.png
<output-root>/cases/<case-id>/indirect-linear.pfm
<output-root>/cases/<case-id>/state.json
```

- `realtime.png`：`800x600` RGB8 PNG；evaluated scene 的 deterministic 2x2 SSAA combined lighting，经 linear resolve、Reinhard 与 exact sRGB 后输出。
- `indirect-linear.pfm`：`800x600` RGB32F little-endian PFM；只含 indirect lighting，在 tone mapping/sRGB 之前进行 linear 2x2 resolve，row orientation 必须符合 PFM convention。
- `state.json`：只能是 `id` 加输入的 camera pose 与 light position/intensity；数值必须反映实际用于该帧的状态。
- 输出目录已存在时不得混用 stale file；任何文件创建、GPU readback、编码或 flush 失败都必须使 process 返回 non-zero。

## 完成修改前的最低验证

必须从 repository root 运行当前平台对应命令：

```powershell
python .\tools\test.py
```

```bash
python3 ./tools/test.py
```

Linux prerequisites 为 C++ compiler、CMake、Ninja、GLFW、Assimp 与 OpenGL development packages；无 GPU 的 runtime 使用 Mesa llvmpipe + Xvfb。若改动影响 scene、camera、material、light、framebuffer、shader、PRT 或 export，还必须实际运行一次 one-shot export，核对三份输出、`800x600` dimensions、pose round-trip 与 non-zero failure behavior。不得删除、skip 或弱化现有测试来让修改通过。
