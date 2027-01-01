"""カード仕分け機。座標はゲーム側の cm 表記。"""
import os
import sys
from math import cos, sin, pi, hypot

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, rot
from barrels import barrels

k = Kit("Sorter", 2048)
k.part("Base", (0, 0, 0))
barrels(k, "purple")

k.part("Head", (0, 0, 60))


def stud(c, d, r=.55):
    k.lathe(c, [(r, -.1), (r, .1), (.7*r, .32), (0, .39)], "brass", d, 8, 65)


def arch(w, top, radius, foot):
    # 水平な額と左右の四分円をつなぐ
    half = [(w, foot)]
    for i in range(9):
        a = i*pi/16
        half.append((w-radius+radius*cos(a), top-radius+radius*sin(a)))
    return half + [(-y, z) for y, z in reversed(half)]


def band(x, depth, outer, inner, mat, bevel):
    k.strip_prism(arch(*outer), arch(*inner), depth, mat, (x, 0, 0), "x", bevel)


def screen(c, d, w, h):
    k.slab(c, d, w, h, .55, "dark", .18)
    # 長方形の窓で斜めの金網を切り揃える
    for slope in (-1, 1):
        for i in range(-30, 31):
            b = i*2.1
            lo, hi = max(-w/2, -h/2-b), min(w/2, h/2-b)
            if hi-lo < .6:
                continue
            u = (hi+lo)/2
            p = k.on(c, d, u, slope*(u+b), .48+.08*slope)
            k.slab(p, d, hypot(hi-lo, hi-lo), .19, .19, "brass", 0, rot(rz=45*slope))
    k.frame(k.on(c, d, 0, 0, .44), d, w+1.5, h+1.5, 1.25, 1.35, "brass", .26, 2, .42)


# 鋳物の門と前面の二重縁
shell = (39, 78.6, 14, 48)
throat = (24, 70, 4, 48)
band(0, 66, shell, throat, "purple", .85)
band(34, 3.6, (32, 78.3, 11, 48.5), (23.8, 69.8, 9, 48.5), "purple", .6)
band(36, 1.45, (26.1, 71.6, 10.6, 49), (23.65, 69.35, 8.5, 49), "brass", .36)
band(35.8, 1.2, (32, 78.5, 11, 49), (30.85, 77.35, 10, 49), "brass", .25)
k.box((35.85, 0, 74.5), (.48, 41, 5.9), "maroon", .2)
for i in range(-3, 4):
    k.diamond((36.35, i*5.7, 74.5), "x", 4.6, 5.6, "brass", .75)

# 底板、ベルト、状態表示用の窓
k.box((0, 0, 45.6), (67, 78.4, 7.2), "purple", .95)
k.box((34, 0, 45.8), (6.6, 54, 7.5), "purple", .7)
k.slab((37.45, 0, 46.5), "x", 43.8, 3.8, .55, "dark", .1)
k.frame((38.5, 0, 46.5), "x", 44, 4, .65, 2.6, "brass", .16)
k.box((6, 0, 49.7), (62, 45, 1.5), "belt", .6)
# カードはここには置かない。ジョーカーが止まったときだけ、ゲーム側が本物のカードを見せる
for s in (-1, 1):
    k.box((6, 22.9*s, 49.95), (62.6, 1.6, 2.15), "brass", .32)
    k.cyl((0, 23.75*s, 62), 3.8, 1.5, "brass", "y", seg=20)
    for z in (56.5, 62, 69):
        stud((35.8, 28.5*s, z), "x", .64)
    for z in (53, 62):
        stud((36.75, 24.85*s, z), "x", .48)
    for z in (57, 65):
        stud((33, 36*s, z), "x", .62)
    stud((37.3, 24*s, 46), "x", .7)
    # 肩の帯金と通気窓
    band(29*s, 2.4, (40, 79.55, 15, 43), (38.3, 78, 13.5, 43), "brass", .35)
    d = (0, s, 0)
    screen((0, 39.1*s, 58.8), d, 32, 10)
    for x in (-24, 24):
        for z in (46, 54, 63):
            stud((x, 39*s, z), d)
    k.slab((0, 39.1*s, 48), d, 24, 5, .5, "dark")
    k.box((0, 41.7*s, 47.1), (22, 6.6, 1.1), "purple", .35, rot(rx=-15*s))
    k.box((0, 44.8*s, 46.27), (22.2, 1.05, 1.3), "brass", .3)

    for x in (-10.65, 10.65):
        k.box((x, 41.7*s, 47.65), (.8, 6.7, 1.3), "brass", .2, rot(rx=-15*s))
    for x in (-18, 18):
        k.slab((x, 39.25*s, 48.6), d, 3, 6, 1, "purple", .4)
        for z in (46.8, 50.4):
            stud((x, 39.75*s, z), d, .62)
    # 屋根の合わせ目
    k.box((s*17, 0, 78.6), (.55, 50, .45), "purple", .15)
    for y in (-22, -13, 13, 22):
        stud((s*19, y, 78.6), "z")
    # 搬送ガイド
    k.box((16, s*23.55, 56), (21, 1.6, 9), "gunmetal", .7)
    k.box((14, s*22.8, 52.7), (29, 1.1, 2), "steel", .4)
    k.box((14, s*22.8, 55), (29, .8, .65), "brass", .2)

    # 肩を回り込む継ぎ目
    arc = arch(39.05, 78.65, 14, 65)[1:10]
    k.tube([(17, y*s, z) for y,z in arc], .22, "purple", sides=8, straight=True)
    k.tube([(-17, y*s, z) for y,z in arc], .22, "purple", sides=8, straight=True)

# 左側の扉押さえ
k.box((34.25, -32, 47.45), (5.3, 10.8, 10.7), "purple", .85)
k.box((34.45, -32, 52.15), (5.6, 11, 2.2), "brass", .55)
k.slab((36.9, -32, 47.1), "x", 3.5, 7.8, .85, "brass", .32)
k.slab((37.32, -32, 47.2), "x", 1.65, 4.5, .18, "gunmetal", .07)
for z in (44.2, 50.1):
    stud((37.35, -32, z), "x", .5)
for y in (-35.5, -28.5):
    stud((37.25, y, 52.15), "x", .6)

# 右下の操作盤
k.box((34, 32, 49), (5, 13, 13.6), "purple", .8)
k.slab((36.5, 32, 49), "x", 10, 10.6, .25, "gunmetal", .1)
k.frame((36.55, 32, 49), "x", 11, 11.6, .9, .8, "brass", .2)
for y, color in [(29.7, "greenbutton"), (34.3, "redbutton")]:
    k.button((36.6, y, 51), "x", 1.4, color)
    k.bolt((36.6, y, 46.8), "x", 1, "copper" if y > 32 else "brass")

# 背面の点検扉
k.frame((-30, 0, 60), "-x", 52, 26, 3.8, 7.8, "purple", .6)
k.box((-30, 0, 60), (7.8, 4.2, 20), "purple", .4)
k.frame((-34, 0, 60), "-x", 51, 25, 1.6, 1.4, "brass", .3, 4, .52)
for s in (-1, 1):
    # 羽板の隙間からローラーに外光を入れる
    for i in range(-3, 4):
        k.slab((-34.5, 12*s, 60+i*2.54), "-x", 20, 2.35, .42, "iron", .15, rot(rx=42))
    k.frame((-34.35, 12*s, 60), "-x", 21, 19, 1, 1.55, "purple")
    k.rivets_line((-33, 32*s, 51), (-33, 32*s, 69), 4, "-x", .65)

    for z in (52, 67):
        k.box((-33.8, 26.6*s, z), (1.9, 6.5, 3.6), "purple", .35)
        k.cyl((-35, 26*s, z), .88, 4.4, "brass", seg=12)
        stud((-34.75, 28.6*s, z), "-x")
    k.bolt((-33.9, 0, 60+7*s), "-x", .88)
k.tube([(-33.7, 0, 56), (-36, 0, 57), (-36.4, 0, 60), (-36, 0, 63), (-33.7, 0, 64)], .58, "brass", sides=10)

# 回転灯の座
k.lathe((0, 0, 0), [(13, 78), (14, 78.7), (14, 79.6), (13.4, 80), (11, 80),
                    (10.6, 80.8), (0, 80.8)], "brass", seg=40)
for s in (-1, 1):
    k.box((0, 15.5*s, 78.9), (27, 2, 1.4), "brass", .35)
    for x in (-12, 12):
        stud((x, 15.5*s, 79.6), "z", .66)
k.rivets_ring((0, 0, 80), 12.3, 10, "z", .55)

k.part("Roller", (0, 0, 62))
k.cyl((0, 0, 62), 4.65, 46, "steel", "y", seg=32)
for i in range(12):
    a = i*pi/6
    k.box((4.71*cos(a), 0, 62+4.71*sin(a)), (.45, 41, 1.5), "brass", .18, rot(ry=-30*i), 1)
for y in (-21.65, 21.65):
    k.cyl((0, y, 62), 5, 2.6, "brass", "y", seg=28)

k.part("Dome", (0, 0, 80))
k.lathe((0, 0, 80.8), [(0, 0), (8.5, 0), (8.5, 1.5), (8.1, 11), (7.8, 12.8),
                       (7, 14.3), (5.7, 15.5), (4, 16.4), (2, 16.85), (0, 17)], "glow_red", seg=36)
k.part("Cage", (0, 0, 80))
for i in range(4):
    a = pi/4+i*pi/2
    k.tube([(10*cos(a), 10*sin(a), z) for z in (80.5, 94)], .34, "brass", sides=8, straight=True)
for z in (82, 94):
    k.ring((0, 0, z), 10, .43, "brass", seg=36, sides=8)

k.finish(views=[(-28, 12), (11, 8), (145, 24), (-72, 16)], target=(0, 0, 46), dist=288)
