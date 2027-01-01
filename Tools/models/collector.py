"""回収機 (B 案): 青緑の丸い圧力釜 + 真ちゅうの金具 + 前のじゃばらホース + 後ろの出口シュート。

ゲーム側の決まり: 床から 22cm までは脚だけ (カードが通る)。出口の継手は (-60, 0, 24)。
ランプ (Lamp / Lamp2) とゲージは、ゲーム側の部品を前面の計器板 (x = 37 前後) の上に重ねる。
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, Vector, rot  # noqa: E402

k = Kit("Collector", 2048)
k.part("Body")

# ---- 釜 (中心 z 48) ----
ZC = 48.0
R = 33.0
prof = [(0, 20.5), (10, 20.5), (13, 21.5)]
for i in range(1, 12):
    a = math.radians(-66 + 66 * i / 11)
    prof.append((R * math.cos(a), ZC + 27.5 * math.sin(a)))
k.lathe((0, 0, 0), prof, "teal", seg=64, smooth=40)
prof = []
for i in range(0, 13):
    a = math.radians(66 * i / 12)
    prof.append((R * math.cos(a), ZC + 27.5 * math.sin(a)))
k.lathe((0, 0, 0), prof + [(0, prof[-1][1])], "teal", seg=64, smooth=40)
# 胴の継ぎ目: 2 枚重ねのつば + 真ちゅうの鋲
k.pipe_shell((0, 0, ZC - 1.5), R + 2.6, R - 1.5, 2.6, "teal", seg=64, bevel=0.5)
k.pipe_shell((0, 0, ZC + 1.5), R + 2.2, R - 1.5, 2.2, "brass", seg=64, bevel=0.5)
k.rivets_ring((0, 0, ZC + 2.6), R + 0.9, 30, "z", 0.75)
# 縦の帯板
for a in range(0, 360, 45):
    if a == 0:
        continue
    rr = math.radians(a)
    k.tube([(math.cos(rr) * math.cos(t) * (R - 0.1), math.sin(rr) * math.cos(t) * (R - 0.1), ZC + 27.5 * math.sin(t)) for t in [math.radians(4 + 60 * q / 12) for q in range(13)]], 0.45, "teal", sides=8)
    for i in range(7):
        t0 = math.radians(8 + 8 * i)
        rr = math.radians(a + 3.0)
        p = Vector((math.cos(rr) * math.cos(t0) * (R + 0.15), math.sin(rr) * math.cos(t0) * (R + 0.15), ZC + 27.5 * math.sin(t0)))
        if i in (0, 1, 2, 3, 4, 5, 6):
            nrm = Vector((math.cos(rr) * math.cos(t0), math.sin(rr) * math.cos(t0), math.sin(t0) * 1.15))
            k.rivet(p, nrm, 0.6, "brass")
# 留め金
for a in (70, 110, 200, 250, 290, 160):
    rr = math.radians(a)
    o = Vector((math.cos(rr), math.sin(rr), 0))
    k.slab(o * (R + 3.0) + Vector((0, 0, ZC)), o, 3.0, 8.0, 1.6, "brass", 0.4)
    k.cyl(o * (R + 4.2) + Vector((0, 0, ZC + 1)), 0.9, 4.4, "steel", d=(-o.y, o.x, 0), seg=14)
    k.rivet(o * (R + 3.8) + Vector((0, 0, ZC - 2.8)), o, 0.6)

# ---- 吸い込み口 (釜の底。中でファンが回る) ----
k.pipe_shell((0, 0, 20.0), 19.0, 16.0, 4.0, "brass", seg=48)
k.cyl((0, 0, 21.6), 16.2, 0.4, "dark", seg=40, bevel=0)
k.rivets_ring((0, 0, 20.0), 19.0, 12, "z", 0.6, face="out")

# ---- 脚 4 本 ----
for sx in (-1, 1):
    for sy in (-1, 1):
        o = Vector((sx, sy, 0)).normalized()
        top, bot = o * 27.5 + Vector((0, 0, 36)), o * 39.0 + Vector((0, 0, 4.0))
        d = (bot - top).normalized()
        yaw = math.degrees(math.atan2(o.y, o.x))
        tilt = math.degrees(math.atan2((bot - top).dot(o), -(bot - top).z))
        mid = (top + bot) / 2
        L = (bot - top).length
        k.box(mid, (4.4, 5.4, L), "teal", 0.8, rot(ry=-tilt, rz=yaw))
        k.box(top + Vector((0, 0, -1.0)) + o * 1.4, (7.0, 9.0, 8.0), "teal", 0.9, rot(ry=-tilt - 12, rz=yaw))
        k.box(mid - d * (L * 0.30) + o * 0.1, (5.4, 6.4, 2.6), "brass", 0.5, rot(ry=-tilt, rz=yaw))
        k.box(bot - d * 2.0, (5.6, 6.6, 3.2), "brass", 0.5, rot(ry=-tilt, rz=yaw))
        k.foot((bot.x, bot.y, 0), 4.6, 3.6)
        for s in (-1, 1):
            side = Vector((-o.y, o.x, 0)) * s
            k.bolt(top + side * 4.5 + o * 1.4 + Vector((0, 0, -1)), side, 0.8)

# ---- 頭 (釜の上の金網の塔) ----
k.lathe((0, 0, 0), [(0, 73.0), (16, 73.0), (16, 74.6), (14.5, 75.6), (12.6, 75.6), (0, 75.6)], "brass", seg=48)
k.rivets_ring((0, 0, 74.9), 14.6, 14, "z", 0.6)
k.cyl((0, 0, 80.5), 9.6, 10.0, "dark", seg=32, bevel=0)
for i in range(20):
    a = 2 * math.pi * i / 20
    k.cyl((math.cos(a) * 10.2, math.sin(a) * 10.2, 80.5), 0.42, 10.0, "iron", seg=8, bevel=0)
for z in (77.8, 80.5, 83.2):
    k.ring((0, 0, z), 10.3, 0.32, "iron", seg=40, sides=8)
for i in range(4):
    a = math.radians(45 + 90 * i)
    k.box((math.cos(a) * 10.8, math.sin(a) * 10.8, 80.5), (2.0, 2.8, 10.4), "brass", 0.4, rot(rz=45 + 90 * i))
k.lathe((0, 0, 0), [(0, 85.0), (13.4, 85.0), (13.4, 86.6), (12.4, 87.6), (11.6, 90.6), (8.6, 93.8), (5.2, 95.4), (4.6, 95.4), (0, 95.4)], "teal", seg=48)
k.lathe((0, 0, 0), [(12.0, 84.6), (14.0, 84.6), (14.2, 85.3), (13.8, 86.1), (12.0, 86.1)], "brass", seg=48)
k.lathe((0, 0, 0), [(0, 94.8), (5.6, 94.8), (5.6, 96.4), (3.6, 97.2), (3.2, 99.6), (4.2, 100.4), (4.2, 101.6), (2.2, 102.6), (1.5, 105.0), (2.0, 106.2), (1.2, 107.8), (0, 108.4)], "brass", seg=28)

# ---- 補助タンクと真ちゅうの配管 ----
k.cyl((-15.5, 19.0, 76.5), 6.2, 17.0, "teal", d=(1, 0.25, 0), seg=32, bevel=2.4)
for s in (-5.5, 5.5):
    k.pipe_shell(Vector((-15.5, 19.0, 76.5)) + Vector((1, 0.25, 0)).normalized() * s, 6.8, 6.0, 1.4, "brass", d=(1, 0.25, 0), seg=32)
k.box((-15.5, 17.0, 70.0), (10, 7, 6), "iron", 0.6)
k.tube([(-7, 18.5, 79), (1, 17.5, 82), (4, 12, 90), (3, 8, 91)], 1.2, "brass")
k.tube([(4, 9, 90), (16, 16, 90), (23, 19, 82), (25, 20, 68), (25, 20, 60), (21, 17, 55)], 1.25, "brass")
k.tube([(4, -9, 90), (14, -19, 91), (20, -24, 82), (21.5, -25, 68), (21.5, -25, 61), (18, -20, 56)], 1.25, "brass")
for p in ((25, 20, 68), (21.5, -25, 68)):
    k.cyl(p, 2.1, 3.0, "brass", seg=6, bevel=0.3)
    k.cyl((p[0], p[1], p[2] + 9), 1.9, 1.6, "brass", seg=18)
# 圧力計 (右の配管の上)
k.cyl((23.4, 19.2, 84.5), 1.0, 5.0, "brass", seg=14)
k.gauge((24.2, 19.6, 89.0), (1, 0.5, 0.15), 3.2, 30)
# 止め弁のハンドル (左の配管)
k.cyl((20.4, -24.2, 83.5), 1.0, 4.0, "brass", d=(1, -0.6, 0.2), seg=12)
k.ring((22.4, -25.5, 84.0), 2.6, 0.42, "red", d=(1, -0.6, 0.2), seg=24, sides=8)
for a in (0, 60, 120):
    k.slab((22.4, -25.5, 84.0), (1, -0.6, 0.2), 5.0, 0.55, 0.5, "red", 0.1, rot(rz=a))

# ---- 前の計器板 (ランプ 2 つと量のゲージをゲーム側で重ねる) ----
k.box((31.0, 0, 52.5), (9.0, 27.0, 25.0), "teal", 2.2, seg=3)
k.slab((35.8, 0, 52.5), "x", 24.5, 22.5, 0.8, "gunmetal", 0.3)
k.frame((36.1, 0, 52.5), "x", 26.5, 24.5, 1.9, 1.3, "brass", 0.35, 4, 0.55)
k.diamond((36.5, 0, 59.2), "x", 5.0, 7.0, "brass", 0.6, "maroon")
for y in (-8.0, 8.0):
    k.lathe((36.0, y, 58.5), [(3.3, 0), (3.3, 0.9), (2.9, 1.5), (2.4, 1.5), (2.2, 0.6), (0, 0.6)], "brass", "x", 28)
k.frame((36.4, 0, 45.5), "x", 21.0, 6.0, 1.0, 1.2, "brass", 0.25)
k.slab((36.1, 0, 45.5), "x", 19.4, 4.4, 0.3, "glassdark", 0.0)

# ---- 左前のじゃばらホースと、床のブラシ付き吸い込み口 ----
o = Vector((0.50, -0.866, 0))
k.lathe(o * 30.5 + Vector((0, 0, 50)), [(9.6, 0), (9.6, 2.4), (8.6, 3.4), (8.2, 3.4), (8.2, 6.0), (7.4, 6.6), (0, 6.6)], "brass", tuple(o), 36)
k.rivets_ring(o * 32.9 + Vector((0, 0, 50)), 8.9, 10, tuple(o), 0.55)
k.hose([o * 35.5 + Vector((0, 0, 50)), o * 42 + Vector((1, 0, 47.5)), o * 45 + Vector((4, 0, 37)), o * 43 + Vector((10, 2, 23)), o * 38 + Vector((16, 5, 12.5))], 6.0, "rubber", 2.3, 0.17)
n0 = o * 38 + Vector((16, 5, 12.5))
k.pipe_shell(n0 + Vector((0.4, 0.3, -0.6)), 6.7, 5.4, 3.0, "brass", d=(0.30, 0.18, -1), seg=32)
NR = rot(rz=-60)
base = Vector((n0.x + 2.0, n0.y + 1.0, 0))
k.prism([(-15, 3.2), (15, 3.2), (15, 5.4), (6.4, 9.2), (4.2, 12.0), (-4.2, 12.0), (-6.4, 9.2), (-15, 5.4)], 7.0, "steel", base, tuple(o), 0.7)
k.box(base + Vector((0, 0, 3.6)), (9.0, 31.5, 2.0), "steel", 0.5, NR)
for s in (-1, 1):
    k.box(base + NR @ Vector((0, s * 15.4, 4.2)), (9.6, 1.6, 4.4), "brass", 0.4, NR)
    k.bolt(base + NR @ Vector((0, s * 16.2, 4.4)), NR @ Vector((0, s, 0)), 0.8)
k.bristles(base + Vector((0, 0, 3.0)), 29.0, 7.0, 3.0, 420, r=NR @ rot(rx=180) @ rot(rz=90))

# ---- 後ろの出口: 斜めのシュート → 真ちゅうの丸い継手 (-60, 0, 24) ----
a, b = Vector((-20, 0, 66)), Vector((-51, 0, 33))
d = (b - a).normalized()
L = (b - a).length
ang = math.degrees(math.atan2(-d.z, -d.x))
CR = rot(ry=-ang)
mid = (a + b) / 2
k.box(mid + CR @ Vector((0, 0, -3.5)), (L + 6, 20, 1.6), "teal", 0.4, CR)
for s in (-1, 1):
    k.box(mid + CR @ Vector((0, s * 9.8, 0.5)), (L + 6, 1.6, 9.6), "teal", 0.4, CR)
    k.box(mid + CR @ Vector((0, s * 9.8, 5.4)), (L + 7, 2.4, 1.2), "brass", 0.35, CR)
    for i in range(5):
        k.rivet(mid + CR @ Vector((-L / 2 + L * i / 4, s * 10.6, 0.5)), (0, s, 0), 0.65)
k.box(mid + CR @ Vector((0, 0, -2.5)), (L + 4, 17, 0.4), "belt", 0.0, CR)
k.card(mid + CR @ Vector((4, 1, -2.1)), CR @ rot(rz=12))
k.card(mid + CR @ Vector((-8, -2, -2.1)), CR @ rot(rz=-16), 1.0, "cardblue")
k.box((-51, 0, 27.5), (11, 23, 19), "teal", 0.9)
k.frame((-56.6, 0, 27.0), "-x", 24, 20, 2.2, 1.6, "brass", 0.4, 4, 0.6)
k.pipe_shell((-58.5, 0, 24.0), 13.0, 9.0, 4.5, "brass", "x", 40, 0.6)
k.cyl((-57.2, 0, 24.0), 9.2, 0.4, "dark", "x", bevel=0)
k.rivets_ring((-60.8, 0, 24.0), 11.0, 10, "-x", 0.8)
# シュートを床で支える足
for s in (-1, 1):
    k.box((-50, s * 9.0, 11), (3.4, 3.4, 18), "teal", 0.5)
    k.foot((-50, s * 9.0, 0), 3.4, 3.0)
# 釜と箱をつなぐ箱
k.box((-27, 0, 62), (14, 19, 15), "teal", 1.0, CR)

# ---- 吸い込みファン (ゲーム側で回す) ----
k.part("Fan", (0, 0, 18.5))
k.lathe((0, 0, 18.5), [(0, -2.6), (1.6, -2.2), (3.2, -0.8), (3.4, 1.4), (0, 1.4)], "brass", seg=28, smooth=60)
for i in range(6):
    a = 60 * i
    r = rot(rz=a) @ rot(rx=24)
    k.box(rot(rz=a) @ Vector((9.0, 0, 0)) + Vector((0, 0, 18.5)), (12.6, 4.6, 0.35), "steel", 0.12, r)

k.finish(target=(-4, 0, 50), dist=285)
