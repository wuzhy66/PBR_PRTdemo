# 基于 PRT 的静态场景动态光源实时全局光照

> 本文以本项目的 Probe-based Precomputed Radiance Transfer（PRT）实现为主，说明静态几何预计算、动态点光源更新、Spherical Harmonics（SH）压缩与逐像素重建。后半部分保留早期实现的实验截图，用于解释 Probe leaking、SH ringing 等典型问题；这些截图不代表当前默认参数或最终质量。

## 1. 目标与适用范围

本项目要解决的问题是：场景几何保持静态，但点光源的位置和强度可以变化，希望实时得到 direct lighting 与一次 indirect bounce 的近似结果。

当前算法边界如下：

- 静态墙面与立方体；移动几何会使预计算的 Ray/Surfel transport 失效。
- 动态 point light；光源变化时重新计算 Surfel radiance 和 Probe coefficients。
- Direct lighting 使用 PBR 或 Phong adapter；正式默认模式为 Cook-Torrance PBR。
- Indirect transport 只计算 one bounce，并在 receiver 端只保留 diffuse response。
- Probe volume 使用低阶 SH 表示 directional irradiance，使用 3D texture 做空间插值。
- 不计算多次反弹、动态几何 GI、清晰 glossy indirect reflection 或逐 fragment 的精确 indirect visibility。

项目所说的 one indirect bounce 对应下面的路径：

```text
Point light → source Surfel x' → receiver fragment x → camera
                              ↑
                     一次 indirect transport
```

光先在中间表面 `x'` 产生 direct outgoing radiance，再传播到 receiver `x`。`x` 对该 incident radiance 做最终 BRDF response，但不会继续把能量传播到第三个表面。

## 2. Radiometry 与 rendering equation

### 2.1 基本辐射度量

| 量 | 符号 | 定义 | 单位 |
|---|---:|---|---|
| Radiant flux | $\Phi$ | 单位时间传输的辐射能量 | $\mathrm{W}$ |
| Radiant intensity | $I$ | 单位立体角内的 radiant flux | $`\mathrm{W\,sr^{-1}}`$ |
| Irradiance | $E$ | 到达单位表面积的 radiant flux | $`\mathrm{W\,m^{-2}}`$ |
| Radiance | $L$ | 单位投影面积、单位立体角内的 radiant flux | $`\mathrm{W\,m^{-2}\,sr^{-1}}`$ |

Radiance 是沿方向传播的量；Irradiance 是一个点对入射半球积分后的量。BRDF 定义为微分 outgoing radiance 与微分 incident irradiance 的比值：

$$
f_r(x,\omega_i,\omega_o)=\frac{dL_o(x,\omega_o)}{dE_i(x,\omega_i)}.
$$

### 2.2 方向形式的 rendering equation

对表面位置 $x$、outgoing direction $\omega_o$，方向积分形式为：

$$
L_o(x,\omega_o)=L_e(x,\omega_o)+
\int_{\Omega^+(x)}
f_r(x,\omega_i,\omega_o)
L_i(x,\omega_i)
V(x,\omega_i)
\max(0,n_x\cdot\omega_i)
d\omega_i.
$$

其中：

- $L_e$ 是 surface emission；本项目的墙面和立方体不自发光。
- $L_i$ 是从方向 $\omega_i$ 到达 $x$ 的 incident radiance。
- $f_r$ 是 BRDF。
- $V$ 是 visibility，无遮挡为 1，被遮挡为 0。
- $\max(0,n_x\cdot\omega_i)$ 是 projected-area cosine term。
- $\Omega^+(x)$ 是 surface normal 对应的入射半球。

下图给出方向约定：$`\omega_i`$ 与 $`\omega_o`$ 都是从 $x$ 向外定义的方向向量。$`\omega_i`$ 位于 $x$ 的法线半球 $\Omega^+(x)$ 内并指向 incident radiance 的来源，光本身沿 $-\omega_i$ 传播到 $x$；$`\omega_o`$ 从 $x$ 指向 camera。

![Rendering equation 的入射半球与方向约定](prt-realtime-global-illumination.assets/prt-hemisphere-directions.svg)

如果改为对另一个表面点 $x'$ 做面积积分，则 geometry term 应同时包含两端 cosine、距离平方衰减和 visibility；不能只把 $n_x\cdot\omega_i$ 称为完整 geometry term：

$$
G(x,x')=
\frac{
\max(0,n_x\cdot\omega_{xx'})
\max(0,n_{x'}\cdot\omega_{x'x})
}{\|x-x'\|^2}V(x,x').
$$

### 2.3 Direct 与 one-bounce indirect 分解

按照本项目的 transport depth 约定：

$$
L_o(x,\omega_o)\approx L_{direct}(x,\omega_o)+L_{indirect}^{(1)}(x,\omega_o).
$$

对纯 Lambertian receiver，$`f_d=c/\pi`$，一次 indirect lighting 可写为：

$$
L_{indirect}^{(1)}(x)=\frac{c_x}{\pi}E_{indirect}^{(1)}(x),
$$

$$
E_{indirect}^{(1)}(x)=
\int_{\Omega^+(x)}
L_{direct}(x'(\omega_i),-\omega_i)
V(x,\omega_i)
\max(0,n_x\cdot\omega_i)
d\omega_i.
$$

精确计算需要为每个 receiver fragment 积分大量方向并做 visibility query，实时成本过高。本项目用稀疏 Probe 近似空间位置 $x$，再用 Ray/Surfel samples 和 SH 近似方向函数。

## 3. PRT 在本项目中的含义

传统 PRT 把静态 geometry、visibility 和 BRDF 形成的线性 transport operator 预计算出来，使动态低频照明可以快速投影到目标表面。本项目受《The Division》的 radiance-transfer Probe 方案启发，但没有显式保存完整的高维函数
$T(x,\omega_o,\omega_i,x')$；它预计算的是 transport 的静态支撑数据：

- Probe positions；
- 每个 Probe 的 sphere sample directions；
- 每条 Ray 的 nearest-hit Surfel；
- Surfel position、normal、material；
- Ray direction 对应的 SH basis values。

动态 point light 改变时，Light → Surfel visibility 和 Surfel outgoing radiance 会变化，因此仍需更新。Fragment → Surfel 的精确 visibility 没有逐像素计算，而是由附近 Probe 的结果插值近似。

这种设计把最昂贵的静态 Ray/triangle intersection 从每帧移出，同时允许局部光源移动；代价是 spatial interpolation 无法精确表达墙体和立方体边界两侧突然变化的 visibility。

## 4. 算法总览

```text
                            静态预计算
Scene triangles ──→ Probe grid ──→ sphere Rays ──→ nearest-hit Surfels
                                            └────→ SH basis per Ray

                           光源变化时更新
Point light ──→ shade Surfels + light visibility ──→ irradiance convolution
             ──→ SH projection ──→ RGB coefficient 3D textures

                            每个 fragment
Fragment position ──→ interpolate Probe SH coefficients
Fragment normal   ──→ evaluate SH ──→ indirect irradiance
Material/view     ──→ receiver BRDF ──→ indirect outgoing radiance
Direct + indirect ──→ linear HDR output
```

![Probe 分布](prt-realtime-global-illumination.assets/probe-distribution.png)

## 5. 阶段一：静态几何预计算

### 5.1 Probe volume

Probe 均匀放置在房间内部的规则 3D grid 中。当前 baseline 使用 $7\times4\times7=196$ 个 Probe。规则 grid 便于将系数写入 3D textures，并利用硬件 trilinear filtering 做空间插值。

### 5.2 Sphere sampling

每个 Probe 在整个球面上生成 stratified uniform directions。当前 baseline 的参数 `N=10` 表示 $10\times10=100$ 条 Rays，而不是每个维度各自独立的最终 sample count。

对于 uniform-sphere samples $\omega_j$，任意球面积分都可以用 Monte Carlo estimator 近似：

$$
\int_{S^2} f(\omega)d\omega
\approx\frac{4\pi}{R}\sum_{j=0}^{R-1}f(\omega_j),
$$

其中 $R$ 是 Ray 总数。自动化渲染使用固定 seed 保证 samples 可复现；交互模式的历史实现允许使用随时间变化的随机 seed。

### 5.3 Ray 与 Surfel

每条 Ray 保存：

- Probe origin；
- unit direction；
- spherical angles $\theta,\phi$；
- 该方向的 $B^2$ 个 SH basis values。

Ray 与所有 scene triangles 相交，只保留最近的正向 intersection。命中的表面记录为 Surfel：

- position；
- normal；
- material；
- 所属 Probe position；
- 当前光源下朝 Probe 方向的 outgoing radiance。

`surfels` 是只保存命中结果的 compact array，因此还需要 `surfelRayIndices` 保留 Surfel 与原始 Ray direction 的映射。封闭房间中通常每条 Ray 都能命中，但算法不能假设 `Surfel count == Ray count`；未命中的方向必须作为 zero radiance 保留在积分分母中。

主要结构可简化表示为：

```cpp
class Ray {
public:
    glm::vec3 position;
    glm::vec3 direction;
    float theta;
    float phi;
    std::vector<float> sh_functions;
};

class Surfel {
public:
    glm::vec3 position;
    glm::vec3 probePosition;
    glm::vec3 normal;
    Material surfel_material;
    glm::vec3 color; // 当前光源下朝 Probe 的 outgoing radiance
};

class Probe {
public:
    glm::vec3 position;
    std::vector<Ray> rays;
    std::vector<Surfel> surfels;
    std::vector<std::size_t> surfelRayIndices;
    std::vector<glm::vec3> irradiances;
};
```

## 6. 阶段二：动态光源更新

### 6.1 Surfel direct radiance

光源位置或 intensity 变化后，先重新计算每个 Surfel 朝所属 Probe 方向的 direct outgoing radiance。PBR 模式下包括：

- inverse-square point-light falloff；
- Cook-Torrance GGX BRDF；
- surface cosine；
- Light → Surfel CPU shadow Ray visibility。

可概括为：

$$
L_s(x',\omega_{x'\to p})=
V(light,x')
f_r^{source}(x',\omega_l,\omega_{x'\to p})
\frac{I}{r^2}
\max(0,n_{x'}\cdot\omega_l).
$$

这里的 visibility 与 direct-light shadow cubemap 目的相同，但 Probe transport 在 CPU 侧单独追踪 shadow Rays。Point light 移动后，静态 Probe → Surfel hit 不变，Light → Surfel visibility 会重新计算。

### 6.2 从 directional radiance 到 irradiance

对 Probe $p$ 的任意 receiver normal $n$：

$$
E_p(n)=\int_{S^2}L_p(\omega)\max(0,n\cdot\omega)d\omega.
$$

使用 $R$ 个 uniform-sphere samples：

$$
E_p(n)\approx
\frac{4\pi}{R}
\sum_{j=0}^{R-1}
L_p(\omega_j)\max(0,n\cdot\omega_j).
$$

对于 constant radiance $L$, estimator 应收敛到 $\pi L$。当前 baseline 为每个 sample normal 再遍历所有 Surfel directions，因此该 spatial-domain cosine convolution 约为 $O(R^2)$。另一种常见实现是先投影 radiance SH，再对各 band 乘 analytic Lambert kernel；这样可以避免第二次 Monte Carlo convolution，但不属于本文描述的 baseline algorithm。

### 6.3 Irradiance SH projection

得到 sample directions 上的 irradiance 后，将 directional irradiance function 投影到 real SH basis：

$$
C_l^m=\int_{S^2}E_p(\omega)Y_l^m(\omega)d\omega
\approx
\frac{4\pi}{R}
\sum_{j=0}^{R-1}E_p(\omega_j)Y_l^m(\omega_j).
$$

每个 coefficient 都是 RGB vector。光源变化时，Ray directions、SH basis 和 Surfel geometry 不变，只需更新 Surfel colors、irradiance samples 与 coefficients。

交互模式按批次更新 Probe，避免在单帧内处理整个 volume；只有全部 Probe 更新完成后才上传新 coefficient textures。自动化采集会等待 coefficients 稳定后再输出画面。

## 7. 阶段三：3D texture 插值与 fragment reconstruction

### 7.1 SH band 约定

项目代码使用 `bands = B`，实际计算：

$$
l=0,1,\ldots,B-1,
$$

所以 coefficient count 为：

$$
\sum_{l=0}^{B-1}(2l+1)=B^2.
$$

| 项目命名 | 最大 degree $l$ | 每颜色 coefficients |
|---|---:|---:|
| 2-band SH / SH2 | 1 | 4 |
| 3-band SH / SH3 | 2 | 9 |
| 4-band SH / SH4 | 3 | 16 |

“二阶 SH”在不同资料中可能表示 `2-band/4 coefficients`，也可能表示 `degree l=2/9 coefficients`。本文统一使用 band count，避免歧义。当前默认是 3-band SH，即 9 coefficients per color。

下面直接列出 `CalculateSphericalHarmonic` 使用的前四个 real SH bands。这里 $(x,y,z)$ 是 unit direction，满足 $x^2+y^2+z^2=1$；coefficient index 按 $j=l(l+1)+m$ 排列。

#### Band 0（l = 0）

```math
Y_0^0(x,y,z)=\frac{1}{2}\sqrt{\frac{1}{\pi}}
```

#### Band 1（l = 1）

```math
\begin{aligned}
Y_1^{-1}(x,y,z) &= \frac{1}{2}\sqrt{\frac{3}{\pi}}\,y, \\
Y_1^0(x,y,z)    &= \sqrt{\frac{3}{4\pi}}\,z, \\
Y_1^1(x,y,z)    &= \frac{1}{2}\sqrt{\frac{3}{\pi}}\,x.
\end{aligned}
```

#### Band 2（l = 2）

```math
\begin{aligned}
Y_2^{-2}(x,y,z) &= \frac{1}{2}\sqrt{\frac{15}{\pi}}\,xy, \\
Y_2^{-1}(x,y,z) &= \frac{1}{2}\sqrt{\frac{15}{\pi}}\,yz, \\
Y_2^0(x,y,z)    &= \frac{1}{4}\sqrt{\frac{5}{\pi}}\,(-x^2-y^2+2z^2), \\
Y_2^1(x,y,z)    &= \frac{1}{2}\sqrt{\frac{15}{\pi}}\,xz, \\
Y_2^2(x,y,z)    &= \frac{1}{4}\sqrt{\frac{15}{\pi}}\,(x^2-y^2).
\end{aligned}
```

#### Band 3（l = 3）

```math
\begin{aligned}
Y_3^{-3}(x,y,z) &= \frac{1}{4}\sqrt{\frac{35}{2\pi}}\,(3x^2-y^2)y, \\
Y_3^{-2}(x,y,z) &= \frac{1}{2}\sqrt{\frac{105}{\pi}}\,xyz, \\
Y_3^{-1}(x,y,z) &= \frac{1}{4}\sqrt{\frac{21}{2\pi}}\,y(4z^2-x^2-y^2), \\
Y_3^0(x,y,z)    &= \frac{1}{4}\sqrt{\frac{7}{\pi}}\,z(2z^2-3x^2-3y^2), \\
Y_3^1(x,y,z)    &= \frac{1}{4}\sqrt{\frac{21}{2\pi}}\,x(4z^2-x^2-y^2), \\
Y_3^2(x,y,z)    &= \frac{1}{4}\sqrt{\frac{105}{\pi}}\,(x^2-y^2)z, \\
Y_3^3(x,y,z)    &= \frac{1}{4}\sqrt{\frac{35}{2\pi}}\,(x^2-3y^2)x.
\end{aligned}
```

### 7.2 Coefficient texture layout

每个 Probe 有 $B^2$ 个 RGB coefficients。实现将 coefficient index 按每 4 个一组装入 RGBA32F 3D texture，并为 R、G、B 分别保存 texture arrays：

```text
coefficient index 0..3   → group 0 RGBA
coefficient index 4..7   → group 1 RGBA
coefficient index 8..11  → group 2 RGBA
coefficient index 12..15 → group 3 RGBA
```

3-band SH 实际使用前三组中的 9 个有效 coefficient slots。3D texture 的 texel 对应一个 Probe grid position；硬件 linear filtering 对相邻 8 个 Probe 的每个 coefficient 分别做 trilinear interpolation。

### 7.3 SH reconstruction

Fragment shader 使用 surface normal $n$ 重建 indirect irradiance：

$$
\widehat E(x,n)=
\sum_{l=0}^{B-1}\sum_{m=-l}^{l}
\widetilde C_l^m(x)Y_l^m(n)
=\sum_{i=0}^{B^2-1}\widetilde c_i(x)y_i(n),
$$

其中 $\widetilde C_l^m(x)$ 是对邻近 Probe coefficients 做空间插值后的结果。低阶 SH truncation 可能产生负值，因此当前 shader 在进入 BRDF 前执行 non-negative projection：

$$
E_{indirect}=\max(\widehat E,0).
$$

### 7.4 Receiver BRDF

纯 Lambertian receiver 为：

$$
L_{indirect}=E_{indirect}\frac{albedo}{\pi}.
$$

当前 PBR adapter 还应用 energy-conserving diffuse weight：

$$
F_0=\left(\frac{IOR-1}{IOR+1}\right)^2,
$$

$$
k_D=(1-F)(1-metallic),
$$

$$
L_{indirect}=E_{indirect}k_D\frac{albedo}{\pi}.
$$

因此 PBR 路径并不是无条件的 `irradiance * albedo / PI`。Source Surfel 可以使用完整 direct PBR response，但 receiver indirect response 仍只保留 diffuse component。

最终 linear HDR 结果为：

$$
L_{final}=L_{direct}+L_{indirect}.
$$

Tone mapping、sRGB encoding 和 antialiasing 属于显示/采集 pipeline，不属于 PRT transport 本身；所有 BRDF、SH 与 GI 运算都应在线性空间完成。

## 8. 为什么低阶 SH 适合 diffuse GI

Lambert cosine convolution 是 low-pass filter，diffuse irradiance 的高频 SH coefficients 会快速衰减。因此 3-band SH 的 9 coefficients 通常可以表达平滑的 diffuse lighting，同时显著减少 storage 和 fragment cost。

但低阶 SH 无法准确表示：

- 尖锐 shadow/visibility discontinuity；
- 小而亮的高频光源分布；
- glossy reflection lobes；
- 房间边界两侧完全不同的 lighting field。

增加 bands 只提高 directional bandwidth，不会自动增加物理能量，也不保证视觉效果更自然。Ray sample 不足时，高阶 coefficients 反而更容易放大 variance 和 ringing。

## 9. 当前 baseline 参数快照

以下数值用于说明当前 baseline implementation，不是 PRT algorithm 的固定要求；不同 rollout 可以修改 sampling、Probe density、shadow 或 reconstruction：

| 项目 | 当前 baseline |
|---|---|
| Room | $20\times10\times20$ world units |
| Cubes | 6 个，尺寸 $2\times2\times2$ |
| Scene triangles | 6 walls + 6 cubes，共 144 triangles |
| Probe grid | $7\times4\times7=196$ |
| Rays per Probe | $10\times10=100$ |
| Surfel count | 每 Probe 不超过 100；封闭场景通常接近 100 |
| Default SH | 3-band，9 coefficients per RGB channel |
| Material | metallic 0、roughness 1、IOR 1.5、AO 1 |
| Light | dynamic point light，inverse-square falloff |
| Indirect depth | one bounce |
| Spatial reconstruction | coefficient-wise trilinear interpolation |

Raw coefficient payload 不考虑 RGBA packing 时约为：

$$
196\ probes\times9\ coefficients\times3\ channels\times4\ bytes
\approx 20.7\ KiB.
$$

Ray、Surfel、material、SH basis、texture padding 和 OpenGL object overhead 不包含在这个数字中。

## 10. 复杂度与更新延迟

设：

- $P$：Probe count；
- $R$：Rays per Probe；
- $T$：scene triangle count；
- $S\le R$：Surfels per Probe；
- $B^2$：SH coefficient count。

当前 brute-force baseline 的主要成本近似为：

| 阶段 | 复杂度 | 说明 |
|---|---:|---|
| Static Ray intersections | $O(PRT)$ | 每条 Probe Ray 遍历 triangles，保留 nearest hit |
| Dynamic Surfel shading/shadow | $O(PST)$ | 每个 Surfel 的 light visibility 遍历 triangles |
| Irradiance convolution | $O(PRS)$，通常接近 $O(PR^2)$ | 每个 sample normal 汇总所有 Surfel directions |
| SH projection | $O(PRB^2)$ | irradiance samples 投影到 SH |
| Fragment reconstruction | $O(B^2)$ per fragment | texture interpolation 后 evaluate SH |

可扩展方向包括 BVH acceleration、analytic SH cosine convolution、GPU compute update、adaptive Probe placement 和 validity-aware interpolation。这些属于优化或算法变体，不应与 baseline behavior 混写。

## 11. 已知局限与历史问题

### 11.1 Direct shadow 与 indirect visibility

Direct point-light shadow 使用 depth cubemap。Probe transport 中，Surfel 是否能看见动态 point light 则由 CPU shadow Ray 单独计算。如果忽略 Light → Surfel occlusion，被遮挡表面仍会成为间接光源，形成明显漏光。

不考虑 shadow 对 indirect lighting 的影响：

<img src="prt-realtime-global-illumination.assets/indirect-shadow-without-occlusion-1.png" alt="不考虑阴影对间接光影响的效果 1" /><img src="prt-realtime-global-illumination.assets/indirect-shadow-without-occlusion-2.png" alt="不考虑阴影对间接光影响的效果 2" />

考虑 Light → Surfel visibility：

<img src="prt-realtime-global-illumination.assets/indirect-shadow-with-occlusion-1.png" alt="考虑阴影对间接光影响的效果 1" /><img src="prt-realtime-global-illumination.assets/indirect-shadow-with-occlusion-2.png" alt="考虑阴影对间接光影响的效果 2" />

这只能修正 source Surfel 的 illumination。Fragment reconstruction 仍没有精确的 Fragment → Surfel visibility，因此 Probe leaking 不会被完全消除。

### 11.2 3D texture boundary

Probe 只覆盖房间内部。如果 normalized texture coordinate 超出 volume 后发生 wrap，会把一侧墙附近的 coefficients 错误采到另一侧：

<img src="prt-realtime-global-illumination.assets/probe-texture-boundary-artifact-1.png" alt="处理前墙下地面异常效果 1" /><img src="prt-realtime-global-illumination.assets/probe-texture-boundary-artifact-2.png" alt="处理前墙下地面异常效果 2" />

当前基础处理是把三个轴都设为 `GL_CLAMP_TO_EDGE`：

<img src="prt-realtime-global-illumination.assets/probe-texture-boundary-fixed-1.png" alt="处理后墙下地面效果 1" /><img src="prt-realtime-global-illumination.assets/probe-texture-boundary-fixed-2.png" alt="处理后墙下地面效果 2" />

Clamp 可以防止跨边界 wrap，但只是复制最外层 Probe，不是物理正确的 extrapolation。边界 padding、receiver relocation 或显式 validity weights 会更稳健。

### 11.3 立方体内部 Probe

规则 grid 可能把 Probe 放进 solid cube。早期实验过程如下。

增加 indirect shadow 前：

![增加阴影前立方体周围的 Probe](prt-realtime-global-illumination.assets/cube-probe-before-shadow.png)

增加 shadow 后，cube 周围出现异常颜色：

![增加阴影后立方体周围的异常颜色](prt-realtime-global-illumination.assets/cube-probe-shadow-artifact.png)

原因是 solid 内部 Probe 与外部 Probe 的结果被共同插值：

![立方体内外 Probe 插值异常](prt-realtime-global-illumination.assets/cube-probe-interpolation-artifact.png)

移除 back-face illumination 后，内部 Probe 变黑：

![去除反面照亮后的内部 Probe](prt-realtime-global-illumination.assets/cube-probe-inside-black.png)

黑色内部 Probe 又会在 cube 周围形成 dark halo：

![立方体周围的插值黑色异常](prt-realtime-global-illumination.assets/cube-probe-interpolation-dark-halo.png)

历史 workaround 是在计算内部 Probe 时忽略它所在的 cube，让 Rays 命中 cube 外部的几何：

![忽略内部物体后的 Probe](prt-realtime-global-illumination.assets/cube-probe-object-ignored.png)

这样能减小内外 Probe 的突变：

![处理后物体内外 Probe 的光照](prt-realtime-global-illumination.assets/cube-probe-balanced-lighting.png)

该方法是 heuristic，不是严格的 visibility solution。它可能让本应被 cube 阻挡的 transport 穿过实体。更合理的方向包括：

- 把 solid-interior Probe 标记为 invalid；
- interpolation 时只累积 valid Probe 并重新归一化 weights；
- 将 invalid Probe relocate 到可见空间；
- 使用 receiver normal/visibility-aware weighting；
- 在不连续边界增加 Probe density。

### 11.4 SH ringing 与颜色异常

低阶 SH 截断可能在高对比 lighting direction 周围产生正负 lobes。早期实验中，一面绿色而其他面白色时，背向绿色墙的方向出现 magenta artifact：

![绿色墙与白色墙导致的球谐颜色异常 1](prt-realtime-global-illumination.assets/spherical-harmonics-color-artifact-1.png)![绿色墙与白色墙导致的球谐颜色异常 2](prt-realtime-global-illumination.assets/spherical-harmonics-color-artifact-2.png)

改变墙面颜色后，artifact 发生变化：

![黑色墙面下的球谐结果 1](prt-realtime-global-illumination.assets/spherical-harmonics-black-wall-1.png)![黑色墙面下的球谐结果 2](prt-realtime-global-illumination.assets/spherical-harmonics-black-wall-2.png)

![球谐颜色分布叠加结果](prt-realtime-global-illumination.assets/spherical-harmonics-color-overlay.png)

更准确的解释不是“白色包含紫红色”，而是 RGB channels 的 SH approximation error 不同：绿色 channel 可能在某些方向 overshoot 到负值；经过 non-negative clamp 后，剩余红蓝通道相对更强，看起来就呈 magenta。增加 samples、选择合适 band count、non-negative projection 或改用 visibility-aware basis 可以缓解，但无法让低阶 SH 表达真正尖锐的 visibility field。

### 11.5 Monte Carlo noise 与 determinism

100 Rays 对平滑低频 irradiance 可以得到可见结果，但 Probe 附近存在小遮挡物、高对比色墙或局部强光时 variance 仍然明显。Ray count 增加会降低 variance，却同时提高 static intersections、dynamic convolution 和 coefficient update 成本。

用于可重复比较的渲染必须固定 sample sequence。否则每次启动使用不同随机 Rays，图像差异会同时包含算法变化和 sampling noise。

### 11.6 增量更新的时间一致性

交互模式将 Probe updates 分摊到多个 frames，可以降低单帧 stall，但会带来 light 已移动、Probe volume 尚未全部更新的短暂状态。正式 capture 必须等完整 generation 完成；更强的实现可以使用 double-buffered coefficient volumes，在全部更新完成后一次性 swap。

## 12. 历史 SH band 实验

以下图片来自早期实现，用于展示低阶 directional representation 的差异。旧文档使用“二阶/四阶”命名；这里改成无歧义的 2-band/4-band。由于旧实验没有固定 reference、sampling seed 和误差指标，图片只能作为观察，不能证明某个 band count 更准确。

### 12.1 2-band SH（4 coefficients）

Direct only：

<img src="prt-realtime-global-illumination.assets/second-order-direct-light.png" alt="2-band SH 直接光" />

Indirect only：

![2-band SH 间接光](prt-realtime-global-illumination.assets/second-order-indirect-light.png)

![2-band SH 动态间接光](prt-realtime-global-illumination.assets/demo2j.gif)

Direct + indirect：

![2-band SH 直接光与间接光](prt-realtime-global-illumination.assets/second-order-direct-and-indirect-light.png)

![2-band SH 最终效果](prt-realtime-global-illumination.assets/demo.gif)

### 12.2 4-band SH（16 coefficients）

Direct only：

![4-band SH 直接光](prt-realtime-global-illumination.assets/fourth-order-direct-light.png)

Indirect only：

![4-band SH 间接光](prt-realtime-global-illumination.assets/fourth-order-indirect-light.png)

![4-band SH 动态间接光](prt-realtime-global-illumination.assets/demo4j.gif)

Direct + indirect：

![4-band SH 直接光与间接光](prt-realtime-global-illumination.assets/fourth-order-direct-and-indirect-light.png)

![4-band SH 最终效果](prt-realtime-global-illumination.assets/demo4.1.gif)

4-band 结果保留了更多 directional variation，看起来可能更锐利或对比更强；这不表示它天然拥有更多正确能量。需要在相同 samples、seed、color pipeline 和 reference 下比较，才能区分 bandwidth improvement、Monte Carlo variance 与 SH ringing。

## 13. 《The Division》方案与本项目的关系

GDC 2016 的《Global Illumination in Tom Clancy's The Division》使用 radiance-transfer Probes 支持动态光源 bounce lighting，并重点处理 indoor Probe bleeding、内存和 console performance。本项目借用了以下核心思想：

- 静态场景中放置 Probe；
- 从 Probe 发射 Rays，保存 first-hit Surfels；
- 光源变化时更新 Surfel lighting；
- 用低频 basis 压缩 directional transfer；
- 对附近 Probe 做空间插值。

![Probe、Surfel 与射线布局](prt-realtime-global-illumination.assets/probe-surfel-ray-layout.png)

The Division 还使用 Sector/Grid/Brick 等层次化结构聚合和共享 Surfels，以控制 production scene 的 storage 与 update cost：

![Sector Grid 中的 Surfel 单元](prt-realtime-global-illumination.assets/sector-grid-surfel-cells.png)![Brick 中的 Surfel 聚合](prt-realtime-global-illumination.assets/sector-grid-surfel-bricks.png)

这些层次化 Sector/Brick 优化并未完整实现于本 demo，不能与项目当前的每-Probe compact Surfel arrays 混为一谈。

原演讲还比较了 irradiance environment、SH 和 Half-Life 2 ambient cube 等 transfer representations：

![PRT Transfer basis 对比](prt-realtime-global-illumination.assets/prt-transfer-basis-comparison.png)

Ambient cube 只保存六个轴向值，并按 squared normal components reconstruction：

```cpp
float3 AmbientLight(const float3 worldNormal)
{
    float3 nSquared = worldNormal * worldNormal;
    int3 isNegative = (worldNormal < 0.0);
    return nSquared.x * cAmbientCube[isNegative.x]
         + nSquared.y * cAmbientCube[isNegative.y + 2]
         + nSquared.z * cAmbientCube[isNegative.z + 4];
}
```

![Ambient Cube 六个方向](prt-realtime-global-illumination.assets/ambient-cube-directions.png)

本项目选择 SH，是因为 coefficient-wise addition/interpolation 与 spatial reconstruction 简单，而且 diffuse cosine convolution 后的信号本来就是低频的。

## 14. 代码对应关系

- Ray、Surfel、Probe、Monte Carlo convolution、SH projection：[`includes/GI/probe.h`](../includes/GI/probe.h)
- Probe grid、dynamic update、3D coefficient textures：[`src/getting_started/GIApplication/main.cpp`](../src/getting_started/GIApplication/main.cpp)
- SH reconstruction、receiver PBR、direct/indirect composition：[`src/getting_started/GIApplication/light_casters.fs`](../src/getting_started/GIApplication/light_casters.fs)
- 固定 scene/material/light/viewport 条件：[`realtime-render-contract.json`](../realtime-render-contract.json)
- Build、运行和交互说明：[`README.md`](../README.md)

## 15. 参考资料

1. Peter-Pike Sloan, Jan Kautz, John Snyder, *Precomputed Radiance Transfer for Real-Time Rendering in Dynamic, Low-Frequency Lighting Environments*, SIGGRAPH 2002.
2. Nikolay Stefanov, *Global Illumination in Tom Clancy's The Division*, GDC 2016：[GDC Vault](https://www.gdcvault.com/play/1023273/Global-Illumination-in-Tom-Clancy)
3. Gary King, *Real-Time Computation of Dynamic Irradiance Environment Maps*, GPU Gems 2 Chapter 10：[NVIDIA Developer](https://developer.nvidia.com/gpugems/gpugems2/part-ii-shading-lighting-and-shadows/chapter-10-real-time-computation-dynamic)
4. Ravi Ramamoorthi, Pat Hanrahan, *An Efficient Representation for Irradiance Environment Maps*, SIGGRAPH 2001.
