"""左手のコウモリのぬいぐるみ (利用者が選んだ A-3 案): まんまるの紺のボア、金茶のフェルトの耳と羽、刺しゅうの目、八重歯 1 本。

座標はゲームの LeftHand から見た位置 (+X = 顔の向き)。目 (Eyes) はゲーム側で光らせる別部品。
毛は 1 本ずつ生やさない (画面では 1 ピクセルより細くなり、動くとチラつく)。毛並みは焼いた模様で見せる。
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmesh  # noqa: E402
from mathutils import Vector, noise  # noqa: E402

import jipkit  # noqa: E402
from jipkit import Kit, rot  # noqa: E402

k = Kit("Bat", 2048)
BS = (4.6, 5.0, 4.75)                    # 体の半径
EYE_Y, EYE_Z, EYE_W, EYE_H = 2.02, 0.10, 0.92, 1.12
EAR = {"L": Vector((0.0, -2.75, 3.3)), "R": Vector((0.0, 2.75, 3.3))}


def fleece(p):
    """ボアのもこもこ (まとまった粒)"""
    d, _ = noise.voronoi(Vector((p.x, p.y, p.z * 0.7)) * 3.6)
    return 0.075 * (1 - min(1.0, d[0] * 1.4)) + 0.05 * noise.noise(p * 1.1)


def calm(p):
    """顔の部品のまわりは毛足を寝かせる (0 = 平ら)"""
    if p.x < 2.0:
        return 1.0
    e = min(math.hypot((p.y - EYE_Y * s) / (EYE_W * 1.12), (p.z - EYE_Z) / (EYE_H * 1.10)) for s in (-1, 1))
    m = math.hypot(p.y / 1.1, (p.z + 0.75) / 0.85)
    return max(0.0, min(1.0, (min(e, m) - 1.0) * 3.0))


def blob(c, s, mat, seg=150, rings=96, r=None, shape=None, fl=1.0, mask=None):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=seg, v_segments=rings, radius=1.0)
    for v in bm.verts:
        n = v.co.copy()
        q = shape(n) if shape else n
        p = Vector((q.x * s[0], q.y * s[1], q.z * s[2]))
        nn = Vector((n.x / s[0], n.y / s[1], n.z / s[2])).normalized()
        v.co = p + nn * fleece(p + Vector(c)) * fl * (mask(p, n) if mask else 1.0)
    k._place(bm, c, r)
    return k._commit(bm, mat, 80.0)


def width(z):
    """少し下ぶくれ"""
    t = z / BS[2]
    return 1.0 + 0.08 * max(0.0, -t) - 0.06 * max(0.0, t) ** 2


def dango(n):
    w = width(n.z * BS[2])
    return Vector((n.x * w, n.y * w, n.z if n.z > -0.82 else -0.82 + (n.z + 0.82) * 0.4))


def surf(y, z, out=0.0):
    w = width(z)
    yy, zz = y / (BS[1] * w), z / BS[2]
    p = Vector((BS[0] * w * math.sqrt(max(0.0, 1 - yy * yy - zz * zz)), y, z))
    n = Vector((p.x / BS[0] ** 2, p.y / BS[1] ** 2, p.z / BS[2] ** 2)).normalized()
    return p + n * out


def patch(y, z, w, h, mat, out=0.10, puff=0.08, clip=None, seg=48):
    """体の丸みに沿わせた、少しふくらんだ刺しゅう。clip(u, v) で形を切り取る (u, v は -1..1)"""
    bm = bmesh.new()
    rings = []
    R = 10
    for i in range(R + 1):
        f = i / R
        ring = []
        for j in range(seg if i else 1):
            a = 2 * math.pi * j / seg
            u, v = math.cos(a) * f, math.sin(a) * f
            if clip:
                u, v = clip(u, v)
            o = out + puff * (1 - f ** 2.5) if i < R else -0.05
            ring.append(bm.verts.new(surf(y + u * w, z + v * h, o)))
        rings.append(ring)
    for a, b in zip(rings, rings[1:]):
        for j in range(seg):
            q = (j + 1) % seg
            bm.faces.new((a[0], b[j], b[q]) if len(a) == 1 else (a[j], b[j], b[q], a[q]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    return k._commit(bm, mat, 60.0)


# ---- 体・足 ----
k.part("Body")
blob((0, 0, 0), BS, "boa", 250, 160, None, dango, 1.0, lambda p, n: calm(p))
for s in (-1, 1):
    blob((3.0, 1.95 * s, -4.05), (1.45, 1.20, 0.92), "boa", 80, 50, None, None, 0.8)

# ---- 鼻・口・八重歯 ----
k.ellipsoid(surf(0, -0.32, 0.10), (0.28, 0.40, 0.27), "thread", 24, 16)
for s in (-1, 1):
    k.tube([surf(0, -0.50, 0.10), surf(0.05 * s, -0.76, 0.12), surf(0.28 * s, -0.98, 0.12), surf(0.58 * s, -0.92, 0.12), surf(0.80 * s, -0.64, 0.10)], 0.088, "thread", 0.06, 9)
k.lathe(surf(0.42, -0.98, 0.13), [(0, -0.05), (0.24, -0.05), (0.21, 0.18), (0.13, 0.43), (0.04, 0.56), (0, 0.57)], "fang", (0.06, 0, -1), 18, 80.0)

# ---- 羽 (金茶のフェルト。上の縁だけ紺のボア)。The Seer を取ると batwings.py の大きな羽に替わるので、別の部品 ----
k.part("Wings")
for s in (-1, 1):
    top = [(0, 1.25), (1.1, 1.75), (2.25, 1.45), (3.05, 0.55), (3.40, -0.55)]
    low = [(3.05, -0.22), (2.62, -0.12), (2.30, -0.95), (1.95, -0.72), (1.55, -0.72), (1.20, -1.45), (0.8, -1.2), (0, -1.25)]
    half = [(p.x, p.y) for p in jipkit.spline([(a, b, 0) for a, b in top], 0.16)] + [(p.x, p.y) for p in jipkit.spline([(a, b, 0) for a, b in low], 0.16)]
    pts = [(a * s, b) for a, b in half]
    if s < 0:
        pts.reverse()
    a = math.radians(16)
    W = (math.cos(a), math.sin(a) * s, 0)
    at = Vector((0.55, 4.55 * s, -0.25))
    B = jipkit.basis(W)
    k.prism(pts, 0.55, "feltgold", at, W, 0.22)
    line = jipkit.spline([at + B @ Vector((u * s, v, 0)) for u, v in top], 0.12)
    k._sweep(line, [0.46 * (1 - 0.72 * max(0.0, (i / (len(line) - 1) - 0.45) / 0.55) ** 1.6) for i in range(len(line))], "boa", 20, True, 80.0)
    for e in ((2.30, -0.80), (1.20, -1.28)):     # 羽の骨の縫い線
        k.tube([at + B @ Vector((u * s, v, 0.27)) for u, v in ((1.35, 1.45), ((1.35 + e[0]) / 2 + 0.12, (1.45 + e[1]) / 2), e)], 0.05, "feltgoldline", 0.15, 8)


# ---- 耳 (角の丸い三角。根元で動く) ----
def tri_r(a, p=3.6, inr=0.74):
    """角の丸い三角の、角度 a での半径 (上が頂点)"""
    t = sum(max(0.0, math.cos(a - math.radians(q))) ** p for q in (-90, 30, 150))
    return inr * t ** (-1.0 / p)


def tri(n):
    f = tri_r(math.atan2(n.z, n.y))
    return Vector((n.x, n.y * f, n.z * f))


ES = (0.90, 2.05, 2.35)
for side, s in (("L", -1), ("R", 1)):
    k.part("Ear" + side, EAR[side])
    R = rot(rx=-22 * s, rz=12 * s)
    c = EAR[side] + R @ Vector((0, 0, 1.10))
    blob(c, ES, "boa", 130, 84, R, tri, 1.0, lambda p, n: 0.2 if n.x > 0.45 else 1.0)
    # 内側の布: 少しふくらんだ三角を前に縫い付ける
    bm = bmesh.new()
    rings, N = [], 72
    for i in range(11):
        f = i / 10
        ring = []
        for j in range(N if i else 1):
            a = 2 * math.pi * j / N
            g = f * 0.70
            rr = tri_r(a) * g
            x = ES[0] * math.sqrt(1 - g * g)
            ring.append(bm.verts.new((x + (0.13 - 0.05 * f ** 3 if i < 10 else -0.10), math.cos(a) * rr * ES[1], math.sin(a) * rr * ES[2])))
        rings.append(ring)
    for a, b in zip(rings, rings[1:]):
        for j in range(N):
            q = (j + 1) % N
            bm.faces.new((a[0], b[j], b[q]) if len(a) == 1 else (a[j], b[j], b[q], a[q]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    k._place(bm, c, R)
    k._commit(bm, "feltgold", 60.0)

# ---- 目 (刺しゅう: 黒い丸 + 下の琥珀色の三日月 + 白いきらめき) ----
k.part("Eyes")
for s in (-1, 1):
    y = EYE_Y * s
    patch(y, EYE_Z, EYE_W, EYE_H, "eyeblack", 0.05, 0.10)

    bm = bmesh.new()
    g = []
    for i in range(33):
        u = (-1 + 2 * i / 32) * 0.90
        lo = -0.88 * math.sqrt(max(0.0, 1 - (u / 0.91) ** 2))
        hi = max(lo + 0.001, 0.02 - 0.58 * math.sqrt(max(0.0, 1 - (u / 0.91) ** 2)))
        row = []
        for j in range(7):
            f = j / 6
            v = lo + (hi - lo) * f
            rr = min(1.0, math.hypot(u, v))
            row.append(bm.verts.new(surf(y + u * EYE_W, EYE_Z + v * EYE_H, 0.05 + 0.10 * (1 - rr ** 2.5) + (0.045 if 0 < j < 6 and 0 < i < 32 else 0.0))))
        g.append(row)
    for i in range(32):
        for j in range(6):
            bm.faces.new((g[i][j], g[i + 1][j], g[i + 1][j + 1], g[i][j + 1]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = k._commit(bm, "eyeamber", 60.0)
    patch(y + 0.10, EYE_Z + 0.42, 0.26, 0.31, "fang", 0.15, 0.05, None, 28)

k.want_fur = dict(per_cm2=230, length=0.34, lay=1.5)
k.finish(views=[(-16, 9), (0, 5), (50, 12), (160, 14)], target=(0, 0, 0.7), dist=32)
