"""验证 receiver 端 indirect specular 的 SH 重建公式。

在 Python 中重建与 realtime renderer 相同的 probe 管线（10x7x10 grid,
N=20 分层均匀球面采样, surfel = direct radiance, ProjectRadianceFunctionSH),
得到 probe SH radiance 场 C_lm。然后在 receiver 点上对比:

  - split-sum 近似: spec = A_spec(NdotV) * E(R)/pi
      A_spec(NdotV) = MC int D*G*F/(4 cosθo) dωi   (specular albedo, 与 L 无关)
      E(R)          = SH 重建的 irradiance 沿反射方向 R
  - 精确积分:      spec_exact = MC int D*G*F/(4 cosθo) * L(ωi) dωi
      L(ωi) 用同一个 SH 场解析求值（不含 probe 离散误差, 只测公式本身）

同时对比 diffuse 的 kD 选择:
  - kD = 1 - F0（当前 shader, roughness=1 时 fresnelSchlickRoughness -> F0）
  - kD = 1 - A_spec(NdotV)（能量守恒 split-sum）

输出每个 receiver 点的均值/最大误差, 决定 shader 采用哪个公式。
"""

from __future__ import annotations

import argparse
import math
import time

import numpy as np

from reference_renderer import (build_scene, intersect_scene,
                                 brdf_direct_irradiance, ggx_ndf,
                                 geometry_smith, fresnel_schlick, PI,
                                 cosine_weighted_directions)

DTYPE = np.float32


# ---------------------------------------------------------------------------
# SH basis（与 probe.h 的 CalculateSphericalHarmonic(l, m, x, y, z) 一致）
# ---------------------------------------------------------------------------

def sh_basis_9(xyz):
    """输入 (B,3) 或 (3,), 返回 (B,9) 或 (9,)：band 0,1,2 的 real SH 基函数值。"""
    xyz = np.asarray(xyz, dtype=np.float64)
    single = xyz.ndim == 1
    if single:
        xyz = xyz[None, :]
    x, y, z = xyz[:, 0], xyz[:, 1], xyz[:, 2]
    out = np.zeros((xyz.shape[0], 9))
    out[:, 0] = 0.5 * np.sqrt(1.0 / PI)
    out[:, 1] = 0.5 * np.sqrt(3.0 / PI) * y                 # l=1,m=-1
    out[:, 2] = np.sqrt(3.0 / (4.0 * PI)) * z                # l=1,m=0
    out[:, 3] = 0.5 * np.sqrt(3.0 / PI) * x                  # l=1,m=1
    out[:, 4] = 0.25 * np.sqrt(5.0 / PI) * (-x * x - y * y + 2.0 * z * z)  # l=2,m=0
    out[:, 5] = 0.5 * np.sqrt(15.0 / PI) * x * z             # l=2,m=1
    out[:, 6] = 0.5 * np.sqrt(15.0 / PI) * y * z             # l=2,m=-1
    out[:, 7] = 0.25 * np.sqrt(15.0 / PI) * (x * x - y * y)  # l=2,m=2
    out[:, 8] = 0.5 * np.sqrt(15.0 / PI) * x * y             # l=2,m=-2
    if single:
        return out[0]
    return out


# 每 band 的权重：A_l（diffuse irradiance 卷积）与 B_l（GGX roughness=1 prefilter）
A_L = np.array([PI, 2.0 * PI / 3.0, PI / 4.0])
# j -> band
BAND_OF_J = np.array([0, 1, 1, 1, 2, 2, 2, 2, 2])
# GGX(roughness=1) 归一化 prefilter 核的 zonal 系数 [1, 2/3, 1/4]
B_L = np.array([1.0, 2.0 / 3.0, 1.0 / 4.0])


def reconstruct_irradiance(coeffs, dirs):
    """coeffs: (9,3) 或 (B,9,3)；dirs: (B,3) 或 (3,)。返回 E(dirs)（A_l 卷积）。"""
    coeffs = np.asarray(coeffs, dtype=np.float64)
    dirs = np.asarray(dirs, dtype=np.float64)
    y = sh_basis_9(dirs)                       # (B,9) or (9,)
    weights = A_L[BAND_OF_J]                    # (9,)
    if y.ndim == 1:
        return np.einsum('j,jk->k', y * weights, coeffs) if coeffs.ndim == 2 else \
            np.sum(y * weights * coeffs)
    if coeffs.ndim == 3:
        return np.einsum('bj,bjk->bk', y * weights, coeffs)
    return np.einsum('bj,j->b', y * weights, coeffs)


def build_probe_field(vertices, normals, albedos, light_pos, light_color, rng,
                      N=20, grid=None):
    """重建 realtime 的 probe SH radiance 场。

    返回 (probe_positions (P,3), coeffs (P,9,3))。与 main.cpp 相同的 grid:
      x: -9.5..9.5 (10), y: 0.5..9.5 (7), z: -9.5..9.5 (10)
    """
    if grid is None:
        xs = np.linspace(-9.5, 9.5, 10)
        ys = np.linspace(0.5, 9.5, 7)
        zs = np.linspace(-9.5, 9.5, 10)
    else:
        xs, ys, zs = grid
    positions = np.array([[x, y, z] for z in zs for y in ys for x in xs],
                         dtype=np.float64)
    P = positions.shape[0]
    coeffs = np.zeros((P, 9, 3), dtype=np.float64)

    T = vertices.shape[0]
    n_dir = N * N
    scale = 4.0 * PI / n_dir

    for pi, pos in enumerate(positions):
        # 与 GenerateSampleRays 相同的分层均匀球面采样（NxN jittered）。
        u1 = rng.random((N, N))
        u2 = rng.random((N, N))
        a = (np.arange(N)[:, None] + u1) / N
        b = (np.arange(N)[None, :] + u2) / N
        theta = 2.0 * np.arccos(np.sqrt(np.clip(1.0 - a, 0.0, 1.0)))
        phi = 2.0 * PI * b
        dirs = np.stack([np.sin(theta) * np.cos(phi),
                         np.sin(theta) * np.sin(phi),
                         np.cos(theta)], axis=-1).reshape(n_dir, 3)

        # ray-scene 求交（从 probe 位置出发）。
        o = np.broadcast_to(pos[None, :], (n_dir, 3)).astype(np.float64)
        hit_t, hit_idx, hit_n, hit_found = intersect_scene(o, dirs, vertices, normals)
        hit_p = o + dirs * hit_t[:, None]

        # surfel direct radiance：view = 指向 receiver(=probe)，即 -dir。
        surfel_rad = np.zeros((n_dir, 3))
        vis = np.nonzero(hit_found)[0]
        if len(vis) > 0:
            w = hit_found[vis]
            to_light = light_pos[None, :] - hit_p[vis]
            dist = np.linalg.norm(to_light, axis=1)
            l = to_light / (dist[:, None] + 1e-6)
            v = -dirs[vis]
            v = v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-6)
            # surfel 端 shadow（与 reference 一致）。
            s_orig = hit_p[vis] + hit_n[vis] * 1e-3
            s_t, _, _, s_found = intersect_scene(s_orig, l, vertices, normals,
                                                 t_max=dist - 1e-4)
            alb = albedos[hit_idx[vis]]
            visible = ~s_found
            vis2 = vis[visible]
            surfel_rad[vis2] = brdf_direct_irradiance(
                hit_n[vis2], v[visible], l[visible], l[visible], dist[visible],
                alb[visible], light_color, 0.0, 1.0, 1.5)

        # 投影 radiance -> SH：C_lm = (4π/N) sum_k Y_lm(dir_k) L_k
        y = sh_basis_9(dirs)                    # (n_dir,9)
        coeffs[pi] = scale * (y.T @ surfel_rad)  # (9,3)

    return positions, coeffs


# ---------------------------------------------------------------------------
# receiver 端的 specular 数值实验
# ---------------------------------------------------------------------------

def spec_albedo_mc(n_dot_v, ior, metallic, roughness, samples=262144, seed=1):
    """A_spec(NdotV) = ∫_hemi f_spec(ωi)·cosθi dωi（与 L 无关的 specular albedo）。

    f_spec = D*G*F/(4 n_dot_v n_dot_l + 0.001)，与 reference renderer 分母一致。
    以半球均匀采样：∫ g dω = (2π/N) Σ g(ωi)，这里 g = f_spec·cosθi。
    """
    rng = np.random.default_rng(seed)
    u1 = rng.random(samples)
    u2 = rng.random(samples)
    theta = np.arccos(np.clip(1.0 - u1, 0.0, 1.0))     # cosθ = u1
    phi = 2.0 * PI * u2
    l = np.stack([np.sin(theta) * np.cos(phi),
                  np.sin(theta) * np.sin(phi),
                  np.cos(theta)], axis=-1)
    n = np.array([0.0, 0.0, 1.0])
    v = np.array([0.0, 0.0, n_dot_v])
    v = v / (np.linalg.norm(v) + 1e-9)
    h = v[None, :] + l
    h = h / (np.linalg.norm(h, axis=-1, keepdims=True) + 1e-9)
    n_dot_l = np.maximum(l[:, 2], 0.0)
    n_dot_h = np.maximum(np.einsum('bi,i->b', h, n), 0.0)
    h_dot_v = np.maximum(np.einsum('bi,i->b', h, v), 0.0)
    f0 = ((ior - 1.0) / (ior + 1.0)) ** 2
    f0_rgb = np.full(3, f0)
    ndf = ggx_ndf(n_dot_h, roughness)
    g = geometry_smith(max(n_dot_v, 0.0), n_dot_l, roughness)
    f = fresnel_schlick(h_dot_v, f0_rgb)               # (samples,3)
    # g = f_spec·cosθi = D*G*F*n_dot_l/(4 n_dot_v n_dot_l + 0.001)
    k = ((ndf * g)[:, None] * f * n_dot_l[:, None]
         / (4.0 * max(n_dot_v, 0.0) * n_dot_l[:, None] + 0.001))   # (samples,3)
    # 半球均匀采样 pdf = 1/(2π)；标量 F0 dielectric 下取任意 channel。
    return (2.0 * PI / samples) * np.sum(k[:, 0])


def exact_brdf_over_field(coeffs_interp, n, v, albedo, Ndir=512, seed=7):
    """在给定 SH 场上精确积分 receiver 的完整 one-bounce BRDF。

    coeffs_interp: (9,3) trilinear 插值后的 radiance SH。n, v: 归一化方向。
    albedo: (3,)。
    返回 (diffuse, specular)，与 reference renderer 的逐 sample 公式一致：
      diffuse = albedo/π·∫(1-F)·L·cosθi dωi
      specular = ∫ f_spec·F·L·cosθi dωi，f_spec = D·G/(4 n_dot_v n_dot_l + 0.001)
    用围绕 n 的 uniform hemisphere MC（pdf=1/2π），L 由 SH 解析求值。
    """
    rng = np.random.default_rng(seed)
    u1 = rng.random(Ndir)
    u2 = rng.random(Ndir)
    theta = np.arccos(np.clip(1.0 - u1, 0.0, 1.0))
    phi = 2.0 * PI * u2
    z = n
    ref = np.array([1.0, 0.0, 0.0]) if abs(z[2]) < 0.9 else np.array([0.0, 0.0, 1.0])
    x = np.cross(ref, z)
    x = x / (np.linalg.norm(x) + 1e-9)
    y = np.cross(z, x)
    local = np.stack([np.sin(theta) * np.cos(phi),
                      np.sin(theta) * np.sin(phi),
                      np.cos(theta)], axis=-1)
    Ldir = (x[None, :] * local[:, 0:1] + y[None, :] * local[:, 1:2]
            + z[None, :] * local[:, 2:3])
    h = v[None, :] + Ldir
    h = h / (np.linalg.norm(h, axis=-1, keepdims=True) + 1e-9)
    n_dot_l = np.maximum(np.einsum('bi,i->b', Ldir, n), 0.0)
    n_dot_h = np.maximum(np.einsum('bi,i->b', h, n), 0.0)
    h_dot_v = np.maximum(np.einsum('bi,i->b', h, v), 0.0)
    n_dot_v = max(np.dot(n, v), 0.0)
    f0 = ((1.5 - 1.0) / (1.5 + 1.0)) ** 2
    f0_rgb = np.full(3, f0)
    ndf = ggx_ndf(n_dot_h, 1.0)
    g = geometry_smith(n_dot_v, n_dot_l, 1.0)
    f = fresnel_schlick(h_dot_v, f0_rgb)
    # f_spec·cosθi = D*G*F*n_dot_l/(4 n_dot_v n_dot_l + 0.001)，与 reference 一致
    spec_geom = ((ndf * g)[:, None] * n_dot_l[:, None]
                 / (4.0 * n_dot_v * n_dot_l[:, None] + 0.001))   # (Ndir,1)，F=1 时
    # L(ωi) = Σ C_j Y_j(ωi)：radiance 由 SH 解析求值。
    y = sh_basis_9(Ldir)                                     # (Ndir,9)
    Lrad = np.einsum('bj,jk->bk', y, coeffs_interp)          # (Ndir,3)
    kd = (1.0 - f) * (1.0 - 0.0)                              # (Ndir,3)
    # 均匀半球采样 pdf = 1/(2π)，∫g dω = (2π/N)Σ g
    diff = (2.0 * PI / Ndir) * np.sum(
        kd * (albedo / PI)[None, :] * Lrad * n_dot_l[:, None], axis=0)
    spec = (2.0 * PI / Ndir) * np.sum(
        spec_geom * f * Lrad, axis=0)
    return diff, spec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--light", default="0,5,0")
    ap.add_argument("--intensity", default="150,150,150")
    ap.add_argument("--camera", default="0,4.5,8")
    ap.add_argument("--yaw", type=float, default=-90.0)
    ap.add_argument("--pitch", type=float, default=-12.0)
    ap.add_argument("--fov", type=float, default=45.0)
    ap.add_argument("--stride", type=int, default=16)
    ap.add_argument("--mc", type=int, default=256, help="exact spec 的 MC sample 数")
    args = ap.parse_args()

    t0 = time.time()
    vertices, normals, albedos = build_scene()
    light_pos = np.asarray([float(x) for x in args.light.split(",")], dtype=np.float64)
    light_color = np.asarray([float(x) for x in args.intensity.split(",")], dtype=np.float64)
    cam_pos = np.asarray([float(x) for x in args.camera.split(",")], dtype=np.float64)
    yaw = math.radians(args.yaw)
    pitch = math.radians(args.pitch)
    front = np.array([math.cos(yaw) * math.cos(pitch), math.sin(pitch),
                      math.sin(yaw) * math.cos(pitch)])
    front = front / np.linalg.norm(front)
    right = np.cross(front, np.array([0.0, 1.0, 0.0]))
    right = right / np.linalg.norm(right)
    up = np.cross(right, front)

    print("building probe SH field ...", flush=True)
    rng_probe = np.random.default_rng(1337)
    probe_pos, coeffs_field = build_probe_field(vertices, normals, albedos,
                                                light_pos, light_color, rng_probe)
    print(f"  probes: {probe_pos.shape[0]}, took {time.time()-t0:.1f}s", flush=True)

    # 采样 receiver 点（camera 射线 hit，stride 抽样），得到 world pos/normal/V。
    W, H = 800, 600
    tan_fov_y = math.tan(math.radians(args.fov) / 2.0)
    tan_fov_x = tan_fov_y * (W / H)
    py, px = np.mgrid[0:H, 0:W]
    sub = (0.5, 0.5)   # 单中心 subpixel 用于测试点生成
    ndc_x = 2.0 * (px + sub[0]) / W - 1.0
    ndc_y = 2.0 * (py + sub[1]) / H - 1.0
    dirs = (front[None, None, :] + ndc_x[..., None] * tan_fov_x * right[None, None, :]
            + ndc_y[..., None] * tan_fov_y * up[None, None, :])
    dirs = dirs / np.linalg.norm(dirs, axis=-1, keepdims=True)
    dirs = dirs.reshape(-1, 3)
    sel = (px.reshape(-1) % args.stride == 0) & (py.reshape(-1) % args.stride == 0)
    dirs_sel = dirs[sel]
    o = np.broadcast_to(cam_pos[None, :], (dirs_sel.shape[0], 3))
    hit_t, hit_idx, hit_n, hit_found = intersect_scene(o, dirs_sel, vertices, normals)
    hit_p = o + dirs_sel * hit_t[:, None]
    n_vec = hit_n
    v_vec = cam_pos[None, :] - hit_p
    v_vec = v_vec / (np.linalg.norm(v_vec, axis=1, keepdims=True) + 1e-6)
    alb = albedos[hit_idx]
    pts = hit_p[hit_found]
    ns = n_vec[hit_found]
    vs = v_vec[hit_found]
    als = alb[hit_found]
    print(f"receiver points: {len(pts)}", flush=True)

    # trilinear 插值 SH 系数。
    minp = probe_pos.min(axis=0)
    maxp = probe_pos.max(axis=0)
    # grid 尺寸
    gx = 10; gy = 7; gz = 10
    xc = (pts[:, 0] - minp[0]) / (maxp[0] - minp[0]) * (gx - 1)
    yc = (pts[:, 1] - minp[1]) / (maxp[1] - minp[1]) * (gy - 1)
    zc = (pts[:, 2] - minp[2]) / (maxp[2] - minp[2]) * (gz - 1)
    x0 = np.clip(np.floor(xc).astype(int), 0, gx - 2)
    y0 = np.clip(np.floor(yc).astype(int), 0, gy - 2)
    z0 = np.clip(np.floor(zc).astype(int), 0, gz - 2)
    fx = np.clip(xc - x0, 0.0, 1.0); fy = np.clip(yc - y0, 0.0, 1.0)
    fz = np.clip(zc - z0, 0.0, 1.0)

    # probe_pos 顺序：for z for y for x → index = z*gy*gx + y*gx + x
    def idx(xi, yi, zi):
        return zi * (gy * gx) + yi * gx + xi

    c000 = coeffs_field[idx(x0, y0, z0)]
    c100 = coeffs_field[idx(x0 + 1, y0, z0)]
    c010 = coeffs_field[idx(x0, y0 + 1, z0)]
    c110 = coeffs_field[idx(x0 + 1, y0 + 1, z0)]
    c001 = coeffs_field[idx(x0, y0, z0 + 1)]
    c101 = coeffs_field[idx(x0 + 1, y0, z0 + 1)]
    c011 = coeffs_field[idx(x0, y0 + 1, z0 + 1)]
    c111 = coeffs_field[idx(x0 + 1, y0 + 1, z0 + 1)]
    c0 = c000 + fx[:, None, None] * (c100 - c000) + fy[:, None, None] * (c010 - c000) \
        + fx[:, None, None] * fy[:, None, None] * (c110 - c100 - c010 + c000)
    c1 = c001 + fx[:, None, None] * (c101 - c001) + fy[:, None, None] * (c011 - c001) \
        + fx[:, None, None] * fy[:, None, None] * (c111 - c101 - c011 + c001)
    C = c0 + fz[:, None, None] * (c1 - c0)          # (B,9,3)

    # E(n) 与 E(R)
    E_n = reconstruct_irradiance(C, ns)              # (B,3)
    R = 2.0 * np.einsum('bi,bi->b', vs, ns)[:, None] * ns - vs
    R = R / (np.linalg.norm(R, axis=1, keepdims=True) + 1e-9)
    E_R = reconstruct_irradiance(C, R)               # (B,3)

    n_dot_v = np.clip(np.einsum('bi,bi->b', ns, vs), 0.0, 1.0)

    # A_spec(NdotV) 对每个不同 NdotV 计算（缓存）。标量 F0 dielectric。
    f0 = ((1.5 - 1.0) / (1.5 + 1.0)) ** 2
    uv = np.unique(np.round(n_dot_v, 3))
    A_cache = {u: spec_albedo_mc(u, 1.5, 0.0, 1.0) for u in uv}
    A_spec = np.array([A_cache[round(x, 3)] for x in n_dot_v])

    # 精确 diffuse + specular（SH 场上的 MC 积分，与 reference 逐 sample 公式一致）
    print("exact diffuse+specular over SH field ...", flush=True)
    t1 = time.time()
    B = pts.shape[0]
    spec_exact = np.zeros((B, 3))
    diff_exact = np.zeros((B, 3))
    chunk = 256
    for s in range(0, B, chunk):
        e = min(s + chunk, B)
        for i in range(s, e):
            diff_exact[i], spec_exact[i] = exact_brdf_over_field(
                C[i], ns[i], vs[i], als[i], Ndir=args.mc)
    print(f"  took {time.time()-t1:.1f}s", flush=True)

    # 候选公式
    spec_split = A_spec[:, None] * E_R / PI
    # diffuse 候选
    diff_a = (1.0 - f0) * als / PI * E_n            # 当前 shader: kD = 1-F0
    diff_b = (1.0 - A_spec)[:, None] * als / PI * E_n   # 能量守恒 split-sum
    total_split_a = diff_a + spec_split
    total_split_b = diff_b + spec_split
    total_exact = diff_exact + spec_exact           # 真实 reference 公式（同一 SH 场）

    def stats(name, arr, ref):
        d = arr - ref
        mae = np.abs(d).mean(axis=0)
        rms = np.sqrt((d ** 2).mean(axis=0))
        mae_all = np.abs(d).mean()
        max_all = np.abs(d).max()
        print(f"  {name:28s} MAE=[{mae[0]:.5f},{mae[1]:.5f},{mae[2]:.5f}] "
              f"RMSE=[{rms[0]:.5f},{rms[1]:.5f},{rms[2]:.5f}] "
              f"max={max_all:.5f} meanabs={mae_all:.5f}")

    print("\n=== receiver BRDF 公式对比（相对真实 reference 公式, 同一 SH 场）===")
    print(f"diff_exact 幅度: mean={diff_exact.mean(axis=0)} max={diff_exact.max()}")
    print(f"spec_exact 幅度: mean={spec_exact.mean(axis=0)} max={spec_exact.max()}")
    print(f"A_spec 范围: min={A_spec.min():.5f} max={A_spec.max():.5f}")
    stats("spec_split (A_spec*E(R)/π)", spec_split, spec_exact)
    stats("diff_a (kD=1-F0)  vs diff_exact", diff_a, diff_exact)
    stats("diff_b (kD=1-A_spec) vs diff_exact", diff_b, diff_exact)
    stats("total_a (kD=1-F0)+split", total_split_a, total_exact)
    stats("total_b (kD=1-A_spec)+split", total_split_b, total_exact)

    # E(n) 重建 vs cosine-weighted MC 精确 irradiance（验证 SH 场本身）
    print("\n=== SH 场自身验证：E(n) vs cosine-weighted MC ===")
    mc_n = np.zeros((B, 3))
    rng2 = np.random.default_rng(99)
    subN = min(B, 512)
    for i in range(subN):
        w = cosine_weighted_directions(ns[i:i + 1], rng2, 256).reshape(256, 3)
        y = sh_basis_9(w)
        Lrad = np.einsum('bj,jk->bk', y, C[i])
        mc_n[i] = PI * Lrad.mean(axis=0)
    d = E_n[:subN] - mc_n[:subN]
    print(f"  E(n) MC mean={mc_n[:subN].mean(axis=0)} E(n) SH mean={E_n[:subN].mean(axis=0)}")
    print(f"  MAE={np.abs(d).mean():.5f} max={np.abs(d).max():.5f}")

    print(f"\ntotal {time.time()-t0:.1f}s")


if __name__ == "__main__":
    main()
