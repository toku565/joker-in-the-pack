"""進化したコウモリの羽 (The Seer を取ると、これで横を飛ぶ)。左右 1 枚ずつ。

部品の原点 = 肩。ゲーム側がそこで羽ばたかせる。+X = 前、L は -Y、R は +Y へ伸びる。
下の縁の細い線は eyeamber (ORM の A) で、うっすら光る。
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmesh  # noqa: E402
from mathutils import Vector  # noqa: E402

import jipkit  # noqa: E402
from jipkit import Kit  # noqa: E402

k = Kit("BatWings", 2048)
WRIST = (3.5, 4.1)
TOP = [(-0.5, 0.2), (1.2, 1.7), (2.5, 3.2), WRIST, (5.0, 3.9), (6.7, 2.6), (7.9, 0.6), (8.5, -1.2)]
LOW = [(8.5, -1.2), (7.7, -0.9), (6.9, -0.9), (6.3, -2.3), (5.5, -1.9), (4.6, -2.0), (3.9, -3.3), (3.0, -2.5), (1.9, -2.3), (0.9, -2.6), (-0.5, -1.5)]
BONES = [(6.3, -2.15), (3.9, -3.1), (0.9, -2.4)]


def resample(L, n):
    d = [0.0]
    for a, b in zip(L, L[1:]):
        d.append(d[-1] + (b - a).length)
    out, j = [], 0
    for i in range(n):
        t = d[-1] * i / (n - 1)
        while j < len(d) - 2 and d[j + 1] < t:
            j += 1
        out.append(L[j].lerp(L[j + 1], (t - d[j]) / max(1e-6, d[j + 1] - d[j])))
    return out


for side, s in (("L", -1), ("R", 1)):
    at = Vector((0, 3.0 * s, 0))
    k.part(side, at)

    def w3(u, v, x=0.0):
        """羽の上の点。外へ行くほど後ろへ反る"""
        return at + Vector((x + 0.10 * u - 0.032 * u * u, u * s, v))

    A = resample(jipkit.spline([(a, b, 0) for a, b in TOP], 0.2), 90)
    B = resample(list(reversed(jipkit.spline([(a, b, 0) for a, b in LOW], 0.2))), 90)
    for back in (False, True):
        bm = bmesh.new()
        g = []
        for a, b in zip(A, B):
            row = []
            for j in range(25):
                f = j / 24
                p = a.lerp(b, f)
                puff = 0.16 * math.sin(math.pi * f) ** 0.5 if 0 < f < 1 else 0.0
                row.append(bm.verts.new(w3(p.x, p.y, (-1 if back else 1) * (0.07 + puff))))
            g.append(row)
        flip = back != (s > 0)
        for i in range(89):
            for j in range(24):
                q = (g[i][j], g[i + 1][j], g[i + 1][j + 1], g[i][j + 1])
                try:
                    bm.faces.new(q if not flip else tuple(reversed(q)))
                except ValueError:
                    pass
        bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=0.002)
        k._commit(bm, "feltgold", 80.0)
    # 上の縁: 綿の入った紺のボア。手首がいちばん太く、先へ細く
    n = len(A)
    k._sweep([w3(p.x, p.y) for p in A], [0.30 + 0.34 * math.sin(math.pi * min(1.0, (i / (n - 1)) * 1.15 + 0.12)) ** 0.8 if i < n * 0.76 else max(0.12, 0.50 * (1 - (i / (n - 1) - 0.70) / 0.34)) for i in range(n)], "boa", 20, True, 80.0)
    # 骨
    for e in BONES:
        mid = ((WRIST[0] + e[0]) / 2 + 0.35, (WRIST[1] + e[1]) / 2 + 0.1)
        line = jipkit.spline([w3(*WRIST), w3(*mid), w3(*e)], 0.14)
        k._sweep(line, [0.36 - 0.20 * i / (len(line) - 1) for i in range(len(line))], "boa", 14, True, 80.0)
    # 下の縁の、うっすら光る糸
    k.tube([w3(p.x, p.y) for p in B], 0.085, "eyeamber", straight=True, sides=8)
    # 手首の真ちゅうの小さなつめ
    k.lathe(w3(WRIST[0], WRIST[1] + 0.35), [(0, 0), (0.30, 0.0), (0.34, 0.14), (0.24, 0.5), (0.10, 1.0), (0, 1.12)], "brass", (0.10, 0.35 * s, 1), 20, 60.0)

k.want_fur = dict(per_cm2=230, length=0.30, lay=1.5)
k.finish(views=[(0, 8), (25, 20), (-60, 10), (180, 10)], target=(0, 0, 0.6), dist=52)
