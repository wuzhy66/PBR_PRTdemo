"""离线 one-bounce reference renderer。

用独立的 Python 实现重建与 realtime renderer 相同的 scene 与 PBR 光照模型，
对每个 pixel 计算：

  L = direct（point light，inverse-square + 精确 ray-traced shadow）
    + one-bounce indirect（对 hemisphere 做 cosine-weighted Monte Carlo，
      每个 sample 打到第一 hit 后求该 hit 的 direct radiance）

输出与 renderer ABI 相同的文件：
  <out>/reference.png        800x600，linear 2x2 SSAA resolve + Reinhard + sRGB
  <out>/indirect.pfm         800x600，indirect-only，linear 2x2 resolve，PFM
  <out>/direct.pfm           800x600，direct-only，linear 2x2 resolve，PFM

用法：
  python tools/reference_renderer.py [--out DIR] [--spp N] [--light "x,y,z"]
    [--intensity "r,g,b"] [--camera "x,y,z" --yaw D --pitch D --fov D] [--fast]
"""

from __future__ import annotations

import argparse
import math
import os
import struct
import time
import zlib
from pathlib import Path

import numpy as np

PI = math.pi


# ---------------------------------------------------------------------------
# Geometry：与 GetTrianglePlanes 完全一致的 world-space triangle soup。
# ---------------------------------------------------------------------------

def rotation_matrix(axis, angle_rad):
    """Rodrigues rotation，与 glm::rotate 一致（axis 为单位向量）。"""
    x, y, z = axis[0], axis[1], axis[2]
    c = math.cos(angle_rad)
    s = math.sin(angle_rad)
    C = 1.0 - c
    return np.array([
        [x * x * C + c, x * y * C - z * s, x * z * C + y * s],
        [y * x * C + z * s, y * y * C + c, y * z * C - x * s],
        [z * x * C - y * s, z * y * C + x * s, z * z * C + c],
    ])


def build_box_triangles(lo, hi, normal_override=None):
    """返回一个 box 的 12 个 triangle：每个 face 两条 triangle（(v0,v1,v2,normal)）。"""
    lo = np.asarray(lo, dtype=np.float64)
    hi = np.asarray(hi, dtype=np.float64)
    corners = np.array([
        [lo[0], lo[1], lo[2]], [hi[0], lo[1], lo[2]],
        [hi[0], hi[1], lo[2]], [lo[0], hi[1], lo[2]],
        [lo[0], lo[1], hi[2]], [hi[0], lo[1], hi[2]],
        [hi[0], hi[1], hi[2]], [lo[0], hi[1], hi[2]],
    ], dtype=np.float64)
    faces = [
        (0, 1, 2, 3, np.array([0.0, 0.0, -1.0])),   # -Z
        (5, 4, 7, 6, np.array([0.0, 0.0, 1.0])),    # +Z
        (4, 0, 3, 7, np.array([-1.0, 0.0, 0.0])),   # -X
        (1, 5, 6, 2, np.array([1.0, 0.0, 0.0])),    # +X
        (4, 5, 1, 0, np.array([0.0, -1.0, 0.0])),   # -Y
        (3, 2, 6, 7, np.array([0.0, 1.0, 0.0])),    # +Y
    ]
    tris = []
    for i0, i1, i2, i3, n in faces:
        a, b, c, d = corners[i0], corners[i1], corners[i2], corners[i3]
        tris.append((a, b, c, n))
        tris.append((a, c, d, n))
    return tris


def build_scene():
    """返回 (vertices (N,3,3), normals (N,3))，world space。"""
    # walls：local box [-10,10]x[-10,10]x[-0.1,0.1]
    wall_box = build_box_triangles([-10.0, -10.0, -0.1], [10.0, 10.0, 0.1])
    wall_positions = [
        (0.0, 0.0, 10.0), (0.0, 0.0, 0.0), (0.0, 0.0, -10.0),
        (0.0, 10.0, 0.0), (10.0, 0.0, 0.0), (-10.0, 0.0, 0.0),
    ]
    wall_angles = [0.0, 90.0, 0.0, -90.0, 90.0, -90.0]
    wall_axes = [(1.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 0.0, 0.0),
                 (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 1.0, 0.0)]
    wall_albedos = [
        (0.5, 0.0, 0.0), (0.5, 0.5, 0.5), (0.0, 0.5, 0.0),
        (0.5, 0.5, 0.5), (0.0, 0.0, 0.5), (0.5, 0.5, 0.5),
    ]

    vertices = []
    normals = []
    albedos = []
    for i in range(6):
        R = rotation_matrix(wall_axes[i], math.radians(wall_angles[i]))
        T = np.asarray(wall_positions[i], dtype=np.float64)
        for v0, v1, v2, n in wall_box:
            verts = np.stack([v0, v1, v2]) @ R.T + T
            vertices.append(verts)
            normals.append(R @ np.asarray(n))
            albedos.append(wall_albedos[i])

    # cubes：unit box [-1,1]^3，只有 translation。
    cube_box = build_box_triangles([-1.0, -1.0, -1.0], [1.0, 1.0, 1.0])
    cube_centers = [
        (7.0, 1.0, 6.0), (7.0, 1.0, 0.0), (7.0, 1.0, -6.0),
        (-7.0, 1.0, 6.0), (-7.0, 1.0, 0.0), (-7.0, 1.0, -6.0),
    ]
    for center in cube_centers:
        T = np.asarray(center, dtype=np.float64)
        for v0, v1, v2, n in cube_box:
            verts = np.stack([v0, v1, v2]) + T
            vertices.append(verts)
            normals.append(n)
            albedos.append((0.5, 0.5, 0.5))

    return (np.asarray(vertices, dtype=np.float64),
            np.asarray(normals, dtype=np.float64),
            np.asarray(albedos, dtype=np.float64))


# ---------------------------------------------------------------------------
# PBR shading（与 light_casters.fs / probe.h 一致）
# ---------------------------------------------------------------------------

def fresnel_schlick(cos_theta, f0):
    return f0 + (1.0 - f0) * (1.0 - cos_theta)[..., None] ** 5


def ggx_ndf(n_dot_h, roughness):
    a = roughness * roughness
    a2 = a * a
    n_dot_h2 = n_dot_h * n_dot_h
    denom = PI * (n_dot_h2 * (a2 - 1.0) + 1.0) ** 2
    return a2 / denom


def geometry_schlick_ggx(n_dot_x, roughness):
    r = roughness + 1.0
    k = r * r / 8.0
    return n_dot_x / (n_dot_x * (1.0 - k) + k)


def geometry_smith(n_dot_v, n_dot_l, roughness):
    return geometry_schlick_ggx(n_dot_v, roughness) * geometry_schlick_ggx(n_dot_l, roughness)


def brdf_direct_irradiance(n, v, l, light_dir_norm, dist, albedo, light_color,
                           metallic, roughness, ior):
    """点光源在 hit point 处产生的 radiance（离开表面方向 = 朝 receiver）。

    全部参数支持 (B,3) 向量化；albedo 可为 (B,3)。"""
    n = np.asarray(n, dtype=np.float64)
    v = np.asarray(v, dtype=np.float64)
    light_dir_norm = np.asarray(light_dir_norm, dtype=np.float64)
    albedo = np.asarray(albedo, dtype=np.float64)
    dist = np.asarray(dist, dtype=np.float64)
    light_color = np.asarray(light_color, dtype=np.float64)

    f0_scalar = ((ior - 1.0) / (ior + 1.0)) ** 2
    if albedo.ndim == 1 and n.ndim == 1:
        f0 = np.full(3, f0_scalar)
        f0 = f0 * (1.0 - metallic) + albedo * metallic
    else:
        f0 = np.full_like(albedo, f0_scalar)
        f0 = f0 * (1.0 - metallic) + albedo * metallic

    h = v + light_dir_norm
    h_norm = np.linalg.norm(h, axis=-1, keepdims=True)
    h = h / (h_norm + 1e-12)
    n_dot_h = np.maximum(np.einsum('...i,...i->...', n, h), 0.0)
    n_dot_v = np.maximum(np.einsum('...i,...i->...', n, v), 0.0)
    n_dot_l = np.maximum(np.einsum('...i,...i->...', n, light_dir_norm), 0.0)
    radiance = light_color / (dist * dist)[..., None]
    ndf = ggx_ndf(n_dot_h, roughness)
    g = geometry_smith(n_dot_v, n_dot_l, roughness)
    f = fresnel_schlick(np.maximum(np.einsum('...i,...i->...', h, v), 0.0), f0)
    num = ndf[..., None] * g[..., None] * f
    denom = (4.0 * n_dot_v * n_dot_l + 0.001)[..., None]
    spec = num / denom
    kd = (1.0 - f) * (1.0 - metallic)
    result = (kd * albedo / PI + spec) * radiance * n_dot_l[..., None]
    return result


# ---------------------------------------------------------------------------
# Möller-Trumbore，double-sided（与 linearIntersectTriangle 一致）
# ---------------------------------------------------------------------------

def intersect_scene(origins, dirs, vertices, normals, t_max=None):
    """批量 ray 求交。返回 (t, index, normal, hit) 数组。

    origins, dirs: (B,3)；vertices: (T,3,3)；normals: (T,3)。
    """
    B = origins.shape[0]
    T = vertices.shape[0]
    e1 = vertices[:, 1] - vertices[:, 0]   # (T,3)
    e2 = vertices[:, 2] - vertices[:, 0]   # (T,3)
    dirs_t = np.broadcast_to(dirs[:, None, :], (B, T, 3))
    # pvec = dir x e2 ; (B,T,3)
    pvec = np.cross(dirs_t, e2[None, :, :])
    det = np.einsum('bti,ti->bt', pvec, e1)   # (B,T)
    # 平行（|det| 极小）时跳过
    valid = np.abs(det) > 1e-9
    inv_det = 1.0 / np.where(valid, det, 1.0)
    tvec = origins[:, None, :] - vertices[None, :, 0, :]   # (B,T,3)
    u = np.einsum('bti,bti->bt', tvec, pvec) * inv_det
    qvec = np.cross(tvec, e1)
    v = np.einsum('bti,bti->bt', dirs_t, qvec) * inv_det
    t = np.einsum('bti,ti->bt', qvec, e2) * inv_det

    hit = valid & (u >= 0.0) & (v >= 0.0) & (u + v <= 1.0) & (t > 1e-6)
    if t_max is not None:
        hit &= (t < t_max[:, None])

    # 最近 hit
    t_safe = np.where(hit, t, np.inf)
    best = np.argmin(t_safe, axis=1)          # (B,)
    best_t = t_safe[np.arange(B), best]
    found = np.isfinite(best_t)
    best_n = np.zeros((B, 3))
    best_n[found] = normals[best[found]]
    return best_t, best, best_n, found


# ---------------------------------------------------------------------------
# 主渲染
# ---------------------------------------------------------------------------

def cosine_weighted_directions(normals, rng, count):
    """对每个法线生成 count 个 cosine-weighted hemisphere 方向。返回 (B,count,3)。"""
    B = normals.shape[0]
    u1 = rng.random((B, count))
    u2 = rng.random((B, count))
    r = np.sqrt(u1)
    theta = 2.0 * PI * u2
    # tangent basis
    z = normals
    ref = np.where(np.abs(z[:, 2:3]) < 0.9,
                   np.array([0.0, 0.0, 1.0]), np.array([1.0, 0.0, 0.0]))
    x = np.cross(ref, z)
    x = x / (np.linalg.norm(x, axis=1, keepdims=True) + 1e-12)
    y = np.cross(z, x)
    local = np.stack([r * np.cos(theta), r * np.sin(theta), np.sqrt(np.maximum(0.0, 1.0 - u1))], axis=-1)
    dirs = (x[:, None, :] * local[..., 0:1] + y[:, None, :] * local[..., 1:2]
            + z[:, None, :] * local[..., 2:3])
    dirs = dirs / (np.linalg.norm(dirs, axis=-1, keepdims=True) + 1e-12)
    return dirs


def render(args):
    t0 = time.time()
    vertices, normals, albedos = build_scene()
    # 参考渲染器用于误差测量，float32 足够且约 2x 快；shadow epsilon 在 float32 精度内。
    DTYPE = np.float32
    vertices = vertices.astype(DTYPE)
    normals = normals.astype(DTYPE)
    albedos = albedos.astype(DTYPE)
    T = vertices.shape[0]
    print(f"triangles: {T}")

    light_pos = np.asarray([float(x) for x in args.light.split(",")], dtype=DTYPE)
    light_color = np.asarray([float(x) for x in args.intensity.split(",")], dtype=DTYPE)
    cam_pos = np.asarray([float(x) for x in args.camera.split(",")], dtype=DTYPE)
    yaw = math.radians(args.yaw)
    pitch = math.radians(args.pitch)
    front = np.array([
        math.cos(yaw) * math.cos(pitch),
        math.sin(pitch),
        math.sin(yaw) * math.cos(pitch),
    ], dtype=DTYPE)
    front = front / np.linalg.norm(front)
    right = np.cross(front, np.array([0.0, 1.0, 0.0], dtype=DTYPE))
    right = right / np.linalg.norm(right)
    up = np.cross(right, front)

    W, H = 800, 600
    tan_fov_y = math.tan(math.radians(args.fov) / 2.0)
    tan_fov_x = tan_fov_y * (W / H)

    spp = args.spp
    stride = getattr(args, "stride", 1)
    rng = np.random.default_rng(args.seed)

    # 每个输出 pixel 四个 subpixel（2x2 SSAA）。
    sub = [(0.25, 0.25), (0.75, 0.25), (0.25, 0.75), (0.75, 0.75)]

    direct_total = np.zeros((H, W, 3), dtype=DTYPE)
    indirect_total = np.zeros((H, W, 3), dtype=DTYPE)

    # stride 抽样：只渲染选中的 output pixel，其余保持 0（快速迭代用）。
    _py, _px = np.mgrid[0:H, 0:W]
    sel_pix = (_px % stride == 0) & (_py % stride == 0)
    sel_flat = sel_pix.reshape(-1)
    sel_idx = np.nonzero(sel_flat)[0]
    B_sel = int(sel_idx.shape[0])

    for sx, sy in sub:
        py, px = np.mgrid[0:H, 0:W]
        ndc_x = 2.0 * (px + sx) / W - 1.0
        ndc_y = 2.0 * (py + sy) / H - 1.0
        dirs_all = (front[None, None, :]
                    + ndc_x[..., None] * tan_fov_x * right[None, None, :]
                    + ndc_y[..., None] * tan_fov_y * up[None, None, :])
        dirs_all = dirs_all / np.linalg.norm(dirs_all, axis=-1, keepdims=True)

        B = H * W
        d_all = dirs_all.reshape(B, 3)[sel_flat]

        direct = np.zeros((B, 3), dtype=DTYPE)
        indirect = np.zeros((B, 3), dtype=DTYPE)

        # 所有 ray-scene 求交都分块，避免一次性分配 (B*T,3) 中间数组。
        chunk = 16384
        for start in range(0, B_sel, chunk):
            end = min(start + chunk, B_sel)
            nc = end - start
            o = np.broadcast_to(cam_pos[None, :], (nc, 3)).astype(DTYPE, copy=True)
            d = d_all[start:end]
            hit_t, hit_idx, hit_n, hit_found = intersect_scene(o, d, vertices, normals)
            hit_p = o + d * hit_t[:, None]

            # ---------- direct ----------
            to_light = light_pos[None, :] - hit_p
            dist = np.linalg.norm(to_light, axis=1)
            l = to_light / (dist[:, None] + 1e-6)
            v = cam_pos[None, :] - hit_p
            v = v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-6)

            # 精确 shadow：从 hit 朝 light 求交，若命中更近的 triangle 则遮挡。
            # 原点沿 hit 法线偏移 epsilon，避免 re-hit 自身所在三角形。
            sh_orig = hit_p[hit_found] + hit_n[hit_found] * 1e-3
            s_t, _, _, s_found = intersect_scene(sh_orig, l[hit_found],
                                                 vertices, normals,
                                                 t_max=dist[hit_found] - 1e-4)
            shadowed = np.zeros(nc, dtype=bool)
            shadowed[hit_found] = s_found

            alb = albedos[hit_idx]
            visible = hit_found & ~shadowed
            dval = np.zeros((nc, 3), dtype=DTYPE)
            dval[visible] = brdf_direct_irradiance(
                hit_n[visible], v[visible], l[visible], l[visible], dist[visible],
                alb[visible], light_color, 0.0, 1.0, 1.5)
            direct[sel_idx[start:end]] = dval

            # ---------- indirect（one bounce，cosine-weighted MC） ----------
            hit_pts = hit_p[hit_found]
            hit_ns = hit_n[hit_found]
            hit_als = alb[hit_found]
            hit_v = v[hit_found]
            Bf = int(hit_found.sum())
            if Bf == 0:
                continue

            indirect_found = np.zeros((Bf, 3), dtype=DTYPE)
            # 每次 batch 约 32K indirect rays，分摊 numpy 开销。
            ichunk = max(1, 32768 // spp)
            for istart in range(0, Bf, ichunk):
                iend = min(istart + ichunk, Bf)
                nch = iend - istart
                wdirs = cosine_weighted_directions(hit_ns[istart:iend], rng, spp)
                wdirs = wdirs.reshape(nch * spp, 3)
                worg = np.repeat(hit_pts[istart:iend], spp, axis=0)
                w_t, w_idx, w_n, w_found = intersect_scene(worg, wdirs, vertices, normals)
                w_p = worg + wdirs * w_t[:, None]

                # surfel direct radiance：从 hit point 向 surfel（-wdir）看。
                to_surfel_light = light_pos[None, :] - w_p
                w_dist = np.linalg.norm(to_surfel_light, axis=1)
                w_l = to_surfel_light / (w_dist[:, None] + 1e-6)
                w_v = (-wdirs)
                w_v = w_v / (np.linalg.norm(w_v, axis=1, keepdims=True) + 1e-6)

                w_vis = w_found
                s2_orig = w_p[w_vis] + w_n[w_vis] * 1e-3
                s2_t, _, _, s2_found = intersect_scene(s2_orig, w_l[w_vis],
                                                       vertices, normals,
                                                       t_max=w_dist[w_vis] - 1e-4)
                w_shadow_full = np.zeros(len(w_found), dtype=bool)
                w_shadow_full[w_vis] = s2_found

                surfel_rad = np.zeros((len(w_found), 3), dtype=DTYPE)
                w_alb = albedos[w_idx]
                visible = w_found & ~w_shadow_full
                surfel_rad[visible] = brdf_direct_irradiance(
                    w_n[visible], w_v[visible], w_l[visible], w_l[visible],
                    w_dist[visible], w_alb[visible], light_color, 0.0, 1.0, 1.5)
                surfel_rad = surfel_rad.reshape(nch, spp, 3)

                # 接收点 BRDF：diffuse + specular；cosine-weighted 的 estimator = pi * f * L
                n_recv = hit_ns[istart:iend][:, None, :]
                v_recv = hit_v[istart:iend][:, None, :]
                a_recv = hit_als[istart:iend][:, None, :]
                l_ind = wdirs.reshape(nch, spp, 3)
                n_dot_l = np.maximum(np.einsum('bsi,bsi->bs', n_recv, l_ind), 0.0)
                f0 = ((1.5 - 1.0) / (1.5 + 1.0)) ** 2
                f0_rgb = np.full(3, f0)
                hh = v_recv + l_ind
                hh = hh / (np.linalg.norm(hh, axis=-1, keepdims=True) + 1e-6)
                n_dot_h = np.maximum(np.einsum('bsi,bsi->bs', n_recv, hh), 0.0)
                n_dot_v = np.maximum(np.einsum('bsi,bsi->bs', n_recv, v_recv), 0.0)
                ndf = ggx_ndf(n_dot_h, 1.0)
                g = geometry_smith(n_dot_v, n_dot_l, 1.0)
                f = fresnel_schlick(np.maximum(np.einsum('bsi,bsi->bs', hh, v_recv), 0.0), f0_rgb)
                kd = (1.0 - f) * (1.0 - 0.0)
                spec = ndf[..., None] * g[..., None] * f / (4.0 * n_dot_v * n_dot_l + 0.001)[..., None]
                if args.no_spec:
                    brdf = kd * a_recv / PI
                else:
                    brdf = kd * a_recv / PI + spec
                contrib = PI * brdf * surfel_rad
                indirect_found[istart:iend] = contrib.mean(axis=1)

            indirect[sel_idx[start:end][hit_found]] = indirect_found

        direct_total += direct.reshape(H, W, 3)
        indirect_total += indirect.reshape(H, W, 3)

    # 2x2 SSAA resolve（linear 平均）
    direct_ssaa = direct_total / 4.0
    indirect_ssaa = indirect_total / 4.0
    combined = np.clip(direct_ssaa + indirect_ssaa, 0.0, None)

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    write_pfm(out / "direct.pfm", direct_ssaa)
    write_pfm(out / "indirect.pfm", indirect_ssaa)
    # PNG：linear -> Reinhard -> sRGB
    tone = combined / (combined + 1.0)
    srgb = np.where(tone <= 0.0031308, 12.92 * tone, 1.055 * tone ** (1.0 / 2.4) - 0.055)
    rgb8 = np.clip(srgb * 255.0 + 0.5, 0, 255).astype(np.uint8)
    write_png(out / "reference.png", rgb8)

    print(f"done in {time.time() - t0:.1f}s -> {out}")


# ---------------------------------------------------------------------------
# 输出 writer
# ---------------------------------------------------------------------------

def write_png(path, rgb8):
    """写入 800x600 RGB8 PNG（top-down，第一行 = 图像顶部）。
    场景数组 img[py] 中 py 由 ndc_y = 2*(py+sx)/H - 1 给出，py=0 是屏幕底部
    （图像下部），因此这里从最后一行倒序写入，使 PNG 第一行对应图像上部。
    """
    H, W = rgb8.shape[:2]
    raw = bytearray()
    for y in range(H - 1, -1, -1):
        raw.append(0)
        raw.extend(rgb8[y].tobytes())
    compressed = zlib.compress(bytes(raw), 6)

    def chunk(ctype, data):
        out = struct.pack(">I", len(data))
        out += ctype
        out += data
        crc = zlib.crc32(ctype + data) & 0xffffffff
        out += struct.pack(">I", crc)
        return out

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", compressed)
    png += chunk(b"IEND", b"")
    path.write_bytes(png)


def write_pfm(path, img):
    """写入 RGB32F little-endian PFM（top-down，第一行 = 图像顶部，scale=-1.0）。
    img[py=0] 是屏幕底部（图像下部），因此倒序写入以符合 PFM convention。
    """
    H, W = img.shape[:2]
    flat = img[::-1].astype(np.float32).reshape(-1)
    # PFM 文件字节序为 little-endian（host 字节序，Windows/Linux 均为 LE）。
    data = flat.tobytes()
    header = f"PF\n{W} {H}\n-1.0\n".encode("ascii")
    path.write_bytes(header + data)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="offline one-bounce reference renderer")
    parser.add_argument("--out", default="eval-ref", help="output directory")
    parser.add_argument("--spp", type=int, default=16, help="indirect samples per primary ray")
    parser.add_argument("--stride", type=int, default=1,
                        help="只渲染每 stride 个 output pixel（1=全分辨率，迭代时用大值加速）")
    parser.add_argument("--light", default="0,5,0")
    parser.add_argument("--intensity", default="150,150,150")
    parser.add_argument("--camera", default="0,4.5,8")
    parser.add_argument("--yaw", type=float, default=-90.0)
    parser.add_argument("--pitch", type=float, default=-12.0)
    parser.add_argument("--fov", type=float, default=45.0)
    parser.add_argument("--no-spec", action="store_true",
                        help="receiver 端只保留 diffuse indirect（评估 specular 贡献用）")
    parser.add_argument("--fast", action="store_true", help="快速迭代：低 spp + 大 stride（调试用）")
    parser.add_argument("--seed", type=int, default=20260816,
                        help="MC RNG seed（固定默认值保持确定性；改 seed 用于评估 reference 自身噪声）")
    return parser.parse_args()


if __name__ == "__main__":
    args = parse_args()
    if args.fast:
        args.spp = 8
        args.stride = max(args.stride, 4)
    render(args)
