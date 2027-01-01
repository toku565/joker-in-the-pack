"""樽の中に見えるカードの山 (表面だけ)。pivot = 山の表面の高さ。ゲーム側が上下に動かして量を見せる。"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, rot  # noqa: E402

k = Kit("Heap", 1024)
k.part("Cards")
R = 31.5
k.lathe((0, 0, 0), [(0, -0.4), (18, -0.9), (R, -2.2), (R, -3.4), (0, -3.4)], "card", seg=36, smooth=60)
n = 0
for i in range(900):
    if n >= 120:
        break
    a, d = k.rng.uniform(0, 2 * math.pi), (R - 4.6) * math.sqrt(k.rng.random())
    x, y = math.cos(a) * d, math.sin(a) * d
    z = -0.9 - 1.5 * (d / R) ** 2 + 1.9 * n / 120 + k.rng.uniform(0, 0.5)
    m = rot(rz=k.rng.uniform(0, 360)) @ rot(rx=k.rng.gauss(0, 7), ry=k.rng.gauss(0, 7))
    k.card((x, y, z), m, 0.95, k.rng.choice(("cardred", "cardblue", "cardgreen", "cardblack")))
    n += 1
# 樽の透明なカバー (pivot = 樽の上端 z 28.9。ゲーム側で透明の材質に替える)
k.part("Cover", (0, 0, 40))
k.lathe((0, 0, 40), [(0, 0.15), (31.6, 0.15), (31.6, -0.15), (0, -0.15)], "glassdark", seg=48, smooth=20)

k.finish(views=[(30, 55), (30, 20)], target=(0, 0, 0), dist=150)
