"""コウモリを下から支える左手: 黒い革手袋 + ウールの長袖 (素肌は見えない。茶色の革は素肌に見えるので使わない)。

座標はコウモリ (bat.py) と同じ。カメラはおよそ (51, -8, 14) から見る。+Y が画面の左。
手のひらを上にして、指は向こう側へ。親指は左、小指は右からコウモリを包む。腕は手前の左下へ抜ける。
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmesh  # noqa: E402
import numpy as np  # noqa: E402
import openvdb  # noqa: E402
from mathutils import Vector, noise  # noqa: E402

import jipkit  # noqa: E402
from jipkit import Kit, rot  # noqa: E402


class HandKit(Kit):
    def _bake(self):
        bat = self.parts.pop("Proxy")["obj"]      # 見本の絵のためのコウモリの代わり。書き出さない
        bat.hide_render = True
        super()._bake()


k = HandKit("Hand", 2048)


# ---- 距離の式で、なめらかにつながった手袋を作る ----
def smin(a, b, r):
    h = np.clip(0.5 + 0.5 * (b - a) / r, 0, 1)
    return b * (1 - h) + a * h - r * h * (1 - h)


STEP = 0.125
LO, HI = np.array([-8.5, -8.0, -13.0]), np.array([11.5, 8.5, 0.5])
ax = [np.arange(LO[i], HI[i], STEP) for i in range(3)]
X, Y, Z = np.meshgrid(*ax, indexing="ij")


def capsule(a, b, ra, rb, flat=1.0):
    """a から b への、太さの変わる棒。flat < 1 で上下につぶす"""
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    px, py, pz = X - a[0], Y - a[1], (Z - a[2])
    t = np.clip((px * d[0] + py * d[1] + pz * d[2]) / max(1e-6, d @ d), 0, 1)
    q = np.sqrt((px - t * d[0]) ** 2 + (py - t * d[1]) ** 2 + ((pz - t * d[2]) / flat) ** 2)
    return (q - (ra + (rb - ra) * t)) * (flat if flat < 1 else 1.0)


def hug(phi, theta, off):
    """コウモリの体の表面 (方位 phi、仰角 theta 度) から off だけ離れた点"""
    a, t = math.radians(phi), math.radians(theta)
    n = Vector((math.cos(a) * math.cos(t) / 4.75, math.sin(a) * math.cos(t) / 5.05, math.sin(t) / 4.75)).normalized()
    return Vector((math.cos(a) * math.cos(t) * 4.75, math.sin(a) * math.cos(t) * 5.05, math.sin(t) * 4.75)) + n * off


WRIST = Vector((7.0, 1.6, -8.9))
# 指: (名前, 付け根, 方位, 仰角の並び, 太さ)
FINGERS = [
    ("index", (-2.9, 2.5, -6.9), 148, (-50, -30, -12), 1.02),
    ("middle", (-3.6, 0.5, -7.0), 178, (-50, -28, -8), 1.06),
    ("ring", (-3.0, -1.5, -7.0), 212, (-50, -31, -14), 1.00),
    ("pinky", (-1.4, -3.1, -6.8), 250, (-47, -31, -17), 0.90),
]
paths = {}
body = capsule((5.4, 0.9, -8.0), (-1.6, 1.0, -7.3), 2.3, 1.9, 0.72)
body = smin(body, capsule((5.2, 0.0, -8.0), (-1.2, -1.7, -7.2), 2.2, 1.7, 0.75), 1.2)
body = smin(body, capsule((4.6, 2.8, -7.7), (2.0, 4.2, -6.9), 1.8, 1.55), 1.3)          # 親指の付け根
body = smin(body, capsule((4.9, -1.6, -7.8), (0.2, -3.0, -7.0), 1.75, 1.35), 1.2)       # 小指側
body = smin(body, capsule((5.4, 1.0, -8.1), tuple(WRIST + Vector((1.6, 1.3, -1.9))), 2.35, 2.5, 0.88), 1.2)
for name, base, phi, th, r in FINGERS:
    pts = [Vector(base)] + [hug(phi, t, r + 0.02) for t in th]
    pts[1] = pts[1] + (pts[1] - Vector((0, 0, -2))).normalized() * 0.25
    paths[name] = (pts, r)
    f = capsule((2.0, base[1] * 0.45 + 0.4, -7.7), base, 1.35, r * 1.22)
    for i in range(3):
        ra, rb = r * (1.12 - 0.07 * i), r * (1.05 - 0.07 * i)
        f = smin(f, capsule(pts[i], pts[i + 1], ra, rb), 0.28)
    body = smin(body, f, 0.42)
T = [Vector((2.0, 4.2, -6.9)), hug(72, -41, 1.30), hug(80, -24, 1.08), hug(86, -9, 1.02)]
paths["thumb"] = (T, 1.12)
th = capsule(T[0], T[1], 1.55, 1.24)
th = smin(th, capsule(T[1], T[2], 1.24, 1.14), 0.3)
th = smin(th, capsule(T[2], T[3], 1.14, 0.96), 0.3)
body = smin(body, th, 0.7)
# コウモリの重みで手のひらがくぼむ
ball = (np.sqrt((X / 4.72) ** 2 + (Y / 5.05) ** 2 + (Z / 4.72) ** 2) - 1) * 4.72
body = np.maximum(body, -(ball + 0.03))

grid = openvdb.FloatGrid()
grid.copyFromArray(body.astype(np.float32))
verts, tris, quads = grid.convertToPolygons(isovalue=0.0, adaptivity=0.0)
verts = verts * STEP + LO


def creases(p):
    """関節を横切る、浅い折り目の深さ"""
    w = 0.0
    for pts, r in paths.values():
        for a, q, b in zip(pts, pts[1:], pts[2:]):
            v = p - q
            near = 1.0 - v.length / (r * 1.75)
            if near <= 0.0:
                continue
            t = ((q - a).normalized() + (b - q).normalized()).normalized()
            s = v.dot(t) + 0.10 * noise.noise(p * 1.3)
            w = max(w, min(1.0, near * 2.2) * max(0.0, math.cos(s * 9.0)) ** 3)
    return w


k.part("Body")
bm = bmesh.new()
bv = [bm.verts.new(v) for v in verts]
for q in quads:
    bm.faces.new([bv[i] for i in q])
for t in tris:
    bm.faces.new([bv[i] for i in t])
for _ in range(3):
    bmesh.ops.smooth_vert(bm, verts=bm.verts[:], factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
bm.normal_update()
for v in bm.verts:
    p = v.co.copy()
    v.co = p + v.normal * (0.06 * noise.noise(p * 0.55) - 0.075 * creases(p))
bm.normal_update()
k._commit(bm, "leather", 75.0)


def on_glove(p, d, far=4.0):
    """点 p から向き d の逆へたどって、手袋の表面の点を返す"""
    d = Vector(d).normalized()
    for i in range(int(far / 0.05)):
        q = Vector(p) - d * (i * 0.05)
        ix = [int(round((q[j] - LO[j]) / STEP)) for j in range(3)]
        if all(0 <= ix[j] < body.shape[j] for j in range(3)) and body[ix[0], ix[1], ix[2]] <= 0:
            return q
    return None


def stitch_line(pts, outs, thick=0.045, every=0.34, mat="thread"):
    """縫い目: 沈んだ溝と、点々の糸"""
    S = [on_glove(Vector(p) + Vector(o).normalized() * 2.2, o) for p, o in zip(pts, outs)]
    line = [(s, Vector(o).normalized()) for s, o in zip(S, outs) if s is not None]
    if len(line) < 3:
        return
    k.tube([s + o * 0.01 for s, o in line], 0.085, mat, straight=True, sides=7)
    acc = 0.0
    for (a, oa), (b, ob) in zip(line, line[1:]):
        L = (b - a).length
        acc += L
        if acc >= every and L > 1e-3:
            acc = 0.0
            t = (b - a).normalized()
            side = t.cross(oa).normalized() * 0.17
            k.tube([a + side - t * 0.09 + oa * 0.03, a + side + t * 0.09 + oa * 0.03], thick, "stitchtan", straight=True, sides=6)


jipkit.PLAIN["stitchtan"] = ((0.330, 0.210, 0.110), 0.8, 0.05, 6.0)
# 指の外側を通る縫い目
for name, side in (("thumb", 1), ("pinky", -1), ("ring", -1), ("index", 1)):
    pts, r = paths[name]
    line = jipkit.spline(pts, 0.14)
    outs = []
    for i, p in enumerate(line):
        t = (line[min(i + 1, len(line) - 1)] - line[max(0, i - 1)]).normalized()
        rad = Vector((p.x, p.y, p.z)).normalized()
        outs.append(rad * 0.55 + t.cross(rad) * (0.9 if name in ("thumb", "index") else -0.9) * (-1))
    stitch_line(line, outs)
# 手のひらの側面 (小指側) を手首まで
line = jipkit.spline([(-1.0, -3.6, -7.3), (1.5, -3.7, -7.6), (3.8, -3.0, -8.0), (5.6, -1.9, -8.6)], 0.14)
stitch_line(line, [Vector((0.15, -1, -0.15))] * len(line))
line = jipkit.spline([(2.2, 4.6, -7.4), (3.6, 4.4, -7.8), (5.0, 3.8, -8.4)], 0.14)
stitch_line(line, [Vector((0.5, 1, 0.0))] * len(line))

# 手のひらの当て革の縁 (縫い付けた別の革に見せる)
line = jipkit.spline([(4.9, 3.3, -6.0), (3.9, 1.6, -6.0), (3.7, -0.4, -6.0), (4.5, -2.3, -6.3)], 0.14)
stitch_line(line, [Vector((0.55, 0, 1))] * len(line))

# ---- 手首のベルトと真ちゅうのホック ----
ARM = Vector((0.52, 0.42, -0.74)).normalized()
c = WRIST + Vector((-0.35, -0.25, 0.45))
B = jipkit.basis(tuple(ARM), (1, 0, 0.7))
ring = []
for i in range(60):
    a = 2 * math.pi * i / 60
    o = B @ Vector((math.cos(a), math.sin(a), 0))
    s = on_glove(c + o * 5.0, o, 5.0)
    ring.append((s if s is not None else c + o * 2.4, o))
rad = [(s - c).dot(o) for s, o in ring]
for _ in range(4):       # 縁のがたつきをならす
    rad = [(rad[i - 1] + 2 * rad[i] + rad[(i + 1) % 60]) / 4 for i in range(60)]
ring = [(c + o * (q + 0.04), o) for (_, o), q in zip(ring, rad)]
bm = bmesh.new()
rows = []
for (s, o) in ring:
    rows.append([bm.verts.new(s + o * h + ARM * w) for h, w in ((-0.1, -0.55), (0.14, -0.50), (0.18, 0.0), (0.14, 0.50), (-0.1, 0.55))])
for i in range(60):
    a, b = rows[i], rows[(i + 1) % 60]
    for j in range(4):
        bm.faces.new((a[j], a[j + 1], b[j + 1], b[j]))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
k._commit(bm, "leatherdark", 50.0)   # 茶色の革のベルト
cam = (Vector((51, -8, 14)) - c).normalized()
s, o = max(ring, key=lambda q: q[1].dot(cam))
k.lathe(s + o * 0.16, [(0.48, 0), (0.48, 0.08), (0.40, 0.16), (0.30, 0.13), (0.22, 0.19), (0, 0.22)], "brass", tuple(o), 28)

# ---- 袖 (折り返しのあるウール。手袋の口にかぶさる) ----
P0 = WRIST + ARM * 0.85
bm = bmesh.new()
rows, NS, NA = [], 120, 72
LEN = 27.0
for i in range(NS + 1):
    d = LEN * i / NS
    cc = P0 + ARM * d + Vector((0.0, 0.0, -0.012 * d * d * 0.25))
    base = 3.25 + 0.050 * d
    row = []
    for j in range(NA):
        a = 2 * math.pi * j / NA
        o = B @ Vector((math.cos(a), math.sin(a) * 0.94, 0))
        p = cc + o * base
        fold = 0.0
        if d > 3.4:
            g = min(1.0, (d - 3.4) / 2.0)
            ph = d * 1.15 + 1.6 * noise.noise(Vector((math.cos(a) * 1.1, math.sin(a) * 1.1, d * 0.12))) * 2.2
            fold = g * (0.30 * math.sin(ph) * (0.55 + 0.45 * math.cos(a * 1.0 + d * 0.25)) + 0.16 * noise.noise(p * 0.55))
        row.append(bm.verts.new(p + o * fold))
    rows.append(row)
for a, b in zip(rows, rows[1:]):
    for j in range(NA):
        q = (j + 1) % NA
        bm.faces.new((a[j], a[q], b[q], b[j]))
# 口の内側
inner = [bm.verts.new(v.co + ARM * 1.6 + (P0 + ARM * 1.6 - (v.co + ARM * 1.6)) * 0.07) for v in rows[0]]
for j in range(NA):
    q = (j + 1) % NA
    bm.faces.new((rows[0][q], rows[0][j], inner[j], inner[q]))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
k._commit(bm, "wool", 75.0)
# 折り返しのカフスと、縁のパイピング、真ちゅうのボタン 2 つ
prof = [(3.30, -0.15), (3.62, -0.12), (3.72, 0.05), (3.78, 1.7), (3.84, 3.30), (3.78, 3.48), (3.40, 3.52)]
bm = bmesh.new()
rows = []
for r, d in prof:
    row = []
    for j in range(NA):
        a = 2 * math.pi * j / NA
        o = B @ Vector((math.cos(a), math.sin(a) * 0.94, 0))
        p = P0 + ARM * d + o * r
        row.append(bm.verts.new(p + o * 0.07 * noise.noise(p * 0.6)))
    rows.append(row)
for a, b in zip(rows, rows[1:]):
    for j in range(NA):
        q = (j + 1) % NA
        bm.faces.new((a[j], a[q], b[q], b[j]))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
k._commit(bm, "wool", 60.0)
for d, r in ((-0.05, 3.60), (3.42, 3.80)):
    k.tube([P0 + ARM * d + B @ Vector((math.cos(2 * math.pi * j / 64) * r, math.sin(2 * math.pi * j / 64) * r * 0.94, 0)) for j in range(65)], 0.11, "lining", straight=True, sides=8)
ang = max(range(0, 360, 3), key=lambda q: (B @ Vector((math.cos(math.radians(q)), math.sin(math.radians(q)), 0))).dot(cam))
for dq, d in ((-26, 0.95), (-26, 2.40)):
    a = math.radians(ang + dq)
    o = (B @ Vector((math.cos(a), math.sin(a) * 0.94, 0))).normalized()
    k.lathe(P0 + ARM * d + o * 3.72, [(0.44, 0), (0.44, 0.12), (0.36, 0.20), (0.26, 0.15), (0, 0.17)], "brass", tuple(o), 26)

# ---- 見本の絵だけのコウモリの代わり ----
k.part("Proxy")
k.ellipsoid((0, 0, 0), (4.72, 5.05, 4.72), "boa", 48, 32)
for s in (-1, 1):
    k.ellipsoid((3.0, 1.95 * s, -4.05), (1.45, 1.20, 0.92), "boa", 24, 16)
    k.ellipsoid((4.3, 2.0 * s, 0.1), (0.5, 0.9, 1.1), "dark", 24, 16)
    k.box((0.3, 6.2 * s, 0), (0.5, 3.2, 2.6), "feltgold", 0.2)
    k.ellipsoid((0, 2.9 * s, 4.9), (0.8, 1.5, 2.0), "boa", 24, 16)

k.finish(views=[(-9, 15), (-9, 40), (60, 10), (-80, 10)], target=(2.5, 1.5, -4.0), dist=62)
