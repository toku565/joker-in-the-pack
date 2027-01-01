"""ブロアーの風の素材: 空気の流れの筒 (Stream)、粒を貼る四角 (Quad)、ほこりと風の絵。

    blender -b --factory-startup -P Tools/models/fx.py
Stream: 原点 = 筒の先、+X へ長さ 100・出口の半径 10 に正規化 (ゲーム側で伸ばす)。U = ぐるり、V = 先へ。
Quad: 1x1cm、+X を向く。
"""
import math
import os
import sys

import bmesh
import bpy
import numpy as np

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT = os.path.join(REPO, "RawAssets", "Models", "Fx")
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system = "METRIC"
bpy.context.scene.unit_settings.scale_length = 0.01


def export(bm, name):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    me.shade_smooth()
    me.materials.append(bpy.data.materials.new("m"))
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, name + ".fbx"), use_selection=True, object_types={"MESH"}, global_scale=1.0, apply_unit_scale=True,
                             apply_scale_options="FBX_SCALE_NONE", mesh_smooth_type="OFF", bake_anim=False, add_leaf_bones=False)


bm = bmesh.new()
uv = bm.loops.layers.uv.new("UVMap")
NU, NV = 40, 28
g = []
for i in range(NV + 1):
    v = i / NV
    r = 10.0 * (0.11 + 0.89 * v ** 1.25)
    g.append([bm.verts.new((100 * v, math.cos(2 * math.pi * j / NU) * r, math.sin(2 * math.pi * j / NU) * r)) for j in range(NU)])
for i in range(NV):
    for j in range(NU):
        q = (j + 1) % NU
        f = bm.faces.new((g[i][j], g[i][q], g[i + 1][q], g[i + 1][j]))
        for lp, (a, b) in zip(f.loops, ((j, i), (j + 1, i), (j + 1, i + 1), (j, i + 1))):
            lp[uv].uv = (a / NU, b / NV)
export(bm, "SM_Fx_Stream")
bm = bmesh.new()
uv = bm.loops.layers.uv.new("UVMap")
f = bm.faces.new([bm.verts.new(p) for p in ((0, 0.5, -0.5), (0, -0.5, -0.5), (0, -0.5, 0.5), (0, 0.5, 0.5))])
for lp, c in zip(f.loops, ((0, 0), (1, 0), (1, 1), (0, 1))):
    lp[uv].uv = c
export(bm, "SM_Fx_Quad")

# ---- 絵 ----
rng = np.random.default_rng(11)


def periodic(n, beta, ax=1.0, ay=1.0, lo=0.0, hi=1e9):
    """継ぎ目のない、ゆらぎの絵 (平均 0、ばらつき 1)。ax, ay で横・縦に引き伸ばす。lo より大きなむらと、hi より細かいざらつきは除く"""
    fx, fy = np.meshgrid(np.fft.fftfreq(n) * n * ax, np.fft.fftfreq(n) * n * ay)
    r = np.sqrt(fx ** 2 + fy ** 2)
    r[0, 0] = 1
    s = np.fft.fft2(rng.standard_normal((n, n))) / r ** beta * (r >= lo) * np.exp(-(r / hi) ** 2)
    s[0, 0] = 0
    a = np.real(np.fft.ifft2(s))
    return (a - a.mean()) / a.std()


def smooth(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def save(name, a):
    h, w = a.shape[:2]
    im = bpy.data.images.new(name, w, h, alpha=True, is_data=True)
    im.alpha_mode = "CHANNEL_PACKED"
    im.pixels.foreach_set(a.astype(np.float32).ravel())
    im.filepath_raw = os.path.join(OUT, name + ".png")
    im.file_format = "PNG"
    im.save()


# ほこりのかたまり 4 種 (2x2)。RGB = 明るさ、A = 濃さ
N = 512
sheet = np.zeros((N * 2, N * 2, 4))
yy, xx = np.mgrid[0:N, 0:N] / (N - 1) * 2 - 1
for k in range(4):
    warp, warp2 = periodic(N, 1.6, hi=14) * 0.07, periodic(N, 1.6, hi=14) * 0.07
    rad = np.sqrt((xx * (1.0 + 0.10 * (k % 2)) + warp) ** 2 + (yy + warp2) ** 2)
    body = 1 - smooth(rad, 0.0, 0.88)
    n = periodic(N, 1.5, lo=2.5, hi=34)
    dens = body ** 1.15 * np.clip(0.72 + 0.30 * n, 0.12, 1.25)
    dens = np.clip(dens * (1 - smooth(np.sqrt(xx ** 2 + yy ** 2), 0.80, 0.98)), 0, 1)
    soft = np.real(np.fft.ifft2(np.fft.fft2(dens) * np.exp(-((np.fft.fftfreq(N)[:, None] * N) ** 2 + (np.fft.fftfreq(N)[None, :] * N) ** 2) / 22.0 ** 2)))
    gy, gx = np.gradient(soft)
    shade = np.clip(0.86 + gy * -14, 0.60, 1.0)
    oy, ox = (k // 2) * N, (k % 2) * N
    sheet[oy:oy + N, ox:ox + N, :3] = shade[..., None]
    sheet[oy:oy + N, ox:ox + N, 3] = dens
save("T_Fx_Puff", sheet)
# 空気のすじ: 流れの向き (V) に長い、かすれた線。R = 太いむら、G = 細いすじ
a = np.ones((N, N, 4))
a[..., 0] = smooth(periodic(N, 1.2, 1.0, 7.0, lo=5, hi=46), 0.3, 2.4)
a[..., 1] = smooth(periodic(N, 0.7, 1.0, 22.0, lo=14, hi=120), 1.1, 3.0)
a[..., 2] = smooth(periodic(N, 1.5, 1.0, 2.0, lo=2, hi=20), -0.9, 1.5)
save("T_Fx_Wind", a)
print("[kit] fx done")
