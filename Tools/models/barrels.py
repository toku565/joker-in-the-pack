"""仕分け機・帯掛け仕分け機・箱詰め仕分け機で共通の下半分: IN の樽 (橙, -Y) と OUT の樽 (青緑, +Y)、本体を支える柱。

ゲーム側の決まり: 樽の中心 y = -37.5 / +37.5、半径 35、高さ 2〜28。コンベアの継手は (0, -72.5, 14) と (0, +72.5, 14)。
本体 (Head) は床から 42cm より上だけに作る。
"""
import math

from jipkit import Vector, rot

OFF, R, H = 37.5, 35.0, 28.0


def barrels(k, body="purple"):
    for y, mat in ((-OFF, "orange"), (OFF, "tealbin")):
        s = -1 if y < 0 else 1
        k.lathe((0, y, 0), [(0, 0.6), (R - 1.2, 0.6), (R - 0.4, 1.4), (R - 0.4, H - 1.0), (R - 1.0, H), (R - 2.4, H), (R - 2.8, H - 0.6), (R - 2.8, 3.6), (0, 3.6)], mat, seg=72, smooth=40)
        # 樽板の継ぎ目
        for i in range(24):
            a = 2 * math.pi * (i + 0.5) / 24
            o = Vector((math.cos(a), math.sin(a), 0))
            k.slab(o * (R - 0.35) + Vector((0, y, H / 2)), o, 0.5, H - 3.5, 0.5, mat, 0.12)
        for z in (5.0, 21.5):
            k.pipe_shell((0, y, z), R + 0.9, R - 0.8, 3.0, "brass", seg=72, bevel=0.4)
            k.rivets_ring((0, y, z), R + 0.8, 24, "z", 0.55, face="out")
        k.pipe_shell((0, y, H), R + 0.7, R - 3.0, 1.8, "brass", seg=72, bevel=0.5)
        for a in (-28, 28, 152, 208):
            o = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0))
            k.diamond(o * (R + 0.1) + Vector((0, y, 13.2)), tuple(o), 6.0, 9.0, "brass", 0.8)
        # 透明なカバーの骨 (ガラスの板は heap.py の Cover。ゲーム側で重ねる)
        k.pipe_shell((0, y, H + 0.9), R - 1.6, R - 3.8, 1.2, "brass", seg=72, bevel=0.3)
        for a in (45, 135, 225, 315):
            o = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0))
            k.box(Vector((0, y, H + 1.0)) + o * 19.4, (26.5, 1.3, 0.8), "brass", 0.25, rot(rz=a))
            k.rivet(Vector((0, y, H + 1.45)) + o * 32.0, "z", 0.6)
        k.pipe_shell((0, y, H + 1.0), 7.6, 5.4, 1.1, "brass", seg=32, bevel=0.3)
        k.cyl((0, y, H + 1.0), 5.6, 0.7, mat, seg=28)
        k.tube([(-3.2, y, H + 1.2), (-3.0, y, H + 3.0), (3.0, y, H + 3.0), (3.2, y, H + 1.2)], 0.5, "brass", 0.6, 10)
        # コンベアの継手 (樽の外側)
        d = (0, s, 0)
        k.box((0, s * 70.5, 14), (23, 5, 21), mat, 0.8)
        k.pipe_shell((0, s * 72.6, 14), 11.5, 8.0, 3.4, "brass", d, 40, 0.5)
        k.cyl((0, s * 72.2, 14), 8.2, 1.6, "dark", d, bevel=0)
        k.rivets_ring((0, s * 74.3, 14), 9.8, 8, d, 0.7)
    # 本体を支える柱 (2 つの樽のすき間。前と後ろ)
    for sx in (-1, 1):
        k.box((sx * 31.5, 0, 24), (8.0, 9.0, 40.0), body, 0.9)
        k.box((sx * 31.5, 0, 38.5), (10.0, 13.0, 6.0), body, 0.9)
        k.box((sx * 31.5, 0, 34.5), (9.4, 10.4, 2.0), "brass", 0.5)
        k.box((sx * 31.5, 0, 3.0), (11.0, 11.5, 6.0), "brass", 0.9)
        for y in (-4.0, 4.0):
            k.bolt((sx * 37.0, y, 3.2), (sx, 0, 0), 0.8)
    # 本体から樽へカードを送る短い管
    for y, mat in ((-OFF, "orange"), (OFF, "tealbin")):
        s = -1 if y < 0 else 1
        k.cyl((0, s * 30, 37.5), 7.0, 11.0, mat, seg=36)
        k.pipe_shell((0, s * 30, 41.0), 8.4, 6.5, 2.4, "brass", seg=36)
        k.pipe_shell((0, s * 30, 32.8), 8.0, 5.5, 2.2, "brass", seg=36)
        k.rivets_ring((0, s * 30, 41.0), 8.2, 10, "z", 0.5, face="out")
