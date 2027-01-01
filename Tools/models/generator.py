"""発電機。防振台と排気管は固定、エンジンと発電部は一緒に振動する。"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, rot

k = Kit("Generator", 2048)
k.part("Body", (0, 0, 0))
box = k.box
sides = (-1, 1)


def stud(p, d="z", r=.72, mat="brass"):
    k.lathe(p, [(r, -.16), (r, .36*r), (.8*r, .58*r), (0, .58*r)], mat, d, 6, 25)


def collar(p, r, h, mat="brass", d="z", n=16):
    # 管にかぶせる帯。裏面は管内に隠れる
    a = h/2
    b = min(.3, h*.22)
    k.lathe(p, [(r*.7, -a), (r-b, -a), (r, b-a), (r, a-b),
                (r-b, a), (r*.7, a)], mat, d, n)


def line(pts, r, mat="steel"):
    k.tube(pts, r, mat, step=3, sides=10)


# 台枠、柱脚と防振ゴム
for s in sides:
    for z in (3.4, 11.2):
        box((0, 38*s, z), (116, 10, 1.6), "iron", .3)
        box((53*s, 0, z), (10, 66, 1.6), "iron", .3)
    box((0, 38*s, 7.3), (115, 2.6, 7), "green", .25)
    box((53*s, 0, 7.3), (2.6, 66, 7), "green", .25)
    for t in sides:
        box((47*t, 36*s, 1.5), (16, 14, 3), "brass", .65)
        box((47*t, 39.5*s, 7), (10, 4.5, 8.6), "green", .5)
        k.bolt((47*t, 41.75*s, 7), (0, s, 0), 1.1)
        stud((54*t, 38*s, 12), r=1)
    box((-21, 22*s, 10.8), (59, 9, 2.4), "iron", .3)
    for x in (-36, -9):
        box((x, 22*s, 14), (14, 8.5, 4.4), "rubber", .6)
        box((x, 22*s, 12.35), (16, 10, 1.2), "brass", .4)

for x in (-36,-9,26):
    box((x,0,9), (9,70,4), "green", .5)
for y in (-24,0,24):
    box((30,y,11), (44,6,2.6), "iron", .3)

for s in sides:
    for t in sides:
        box((s*55.7, t*37.8, 7.3), (3.2,10,7), "green", .35)
        stud((s*57.3,t*38,7.3),(s,0,0),1)
        stud((s*54.3,t*29,7.3),(s,0,0),.85)

# 折り曲げた天板と左右の点検扉
box((30, 0, 46), (48, 76, 68), "green", 4, seg=1)
box((30, 0, 17.3), (47, 75, 10.2), "green", 1)
for s in sides:
    d = (0, s, 0)
    box((30, s*38, 45), (37, 1, 54), "gunmetal", .4)
    box((30, s*38.55, 45), (36.4, 1, 53.2), "green", .4)
    for x in (14, 46):
        for z in (21, 45, 69):
            stud((x, s*39, z), d, .85)
    for i in range(8):
        z = 25+5.6*i
        box((30, 39.1*s, z), (28, .45, 3.1), "dark", .15)
        box((30, 40*s, z+.9), (29, 4.6, 1.25), "green", .55, rot(rx=-31*s))
    for x in (10, 50):
        box((x,35*s,77), (3.25,4,8), "green", .4, rot(rx=45*s), seg=1)
        if s == 1:
            box((x, 0, 78), (3.3, 70, 5), "green", 1)
        box((x, 37.6*s, 46), (3.2, 2, 62), "green", .5)
        for z in (17, 74):
            stud((x, 38.6*s, z), d)
    box((30, 14*s, 80.5), (7, 5, 2), "brass", .55)
line([(30,-14,80),(30,-14,86),(30,-11,88),(30,11,88),(30,14,86),(30,14,80)], 1.6, "iron")

# 点検扉の蝶番
for s in sides:
    for z in (26,63):
        box((11.5,39*s,z), (5,1.5,6), "green", .35)
        k.cyl((11.5,40*s,z),1,7,"iron",seg=12)
        for t in sides:
            collar((11.5,40*s,z+2*t),1.2,1.3,n=12)
# 前面。発光部の空間はゲーム側で使う
box((54.4, 0, 56), (1.2, 63, 39), "gunmetal", .5)
k.frame((55,0,56), "x", 64, 40, 1.5, 1.7, "brass", .3, 3, .55)
for y, a in zip((-18,0,18), (-43,24,51)):
    k.gauge((54.95,y,66), "x", 6/1.18, a)
box((55.2, 0, 57), (.6, 60, .7), "iron", .18)
for y in (-20,-12,-4,4):
    box((55.35,y,48), (1,6.3,13), "iron", .45)
    k.cyl((56,y,48), 2.3, 1.8, "brass", "x", seg=12)
    line([(56.5,y,48),(59,y,48),(60,y,46),(60,y,42)], .78)
    k.cyl((60,y,42), 1.12, 3.6, "brass", seg=12)
k.button((54.95,12,48), "x", 3.1)
k.pipe_shell((56.5,24,48), 4.8, 3.5, 3.2, "brass", "x", 32, .24)
k.cyl((55.2,24,48), 3.7, .65, "dark", "x", seg=32, bevel=.1)
box((54.35,0,27), (1,61,17), "green", .45)
box((55,0,28), (.5,53,9), "dark", .1)
k.frame((56,0,28), "x", 55,11,1.5,2.6, "brass", .28)
for y in (-28.6,28.6):
    for z in (21,33):
        stud((54.85,y,z),"x",.8)

# 補助燃料タンク
box((13,0,81), (10,36,4), "iron", .6)
k.cyl((13,0,87), 6, 44, "green", "y", seg=24, bevel=2.6)
for s in sides:
    collar((13,s*15,87), 6.5, 2, d="y", n=24)
k.cyl((13,0,93), 3.5, 2.4, "brass", seg=10)
line([(13,21,87),(13,27,87),(10,30,85),(9,30,78)],1,"copper")

for x in (10,50):
    for y in (-31,-19,19,31):
        stud((x,y,80.5),r=.7)
# タンクの出口金具
collar((13,22,87),2.3,3,d="y",n=6)
collar((9,30,80.8),2,2.4,n=8)
# 排気管の曲がりと開いた口
k.cyl((-40,-22,123.9),5,31.8,"steel",seg=24)
for z in (112,126,139):
    collar((-40,-22,z),5.85,2.5,n=24)
path = [(-40,-22,138)]
for i in range(11):
    a = math.pi*i/20
    path.append((-53+13*math.cos(a),-22,139.3+13*math.sin(a)))
path.append((-55,-22,152.3))
k.tube(path,5,"steel",sides=24,straight=True)
k.lathe((-55,-22,152.3), [(4.9,-1),(5.5,0),(5.7,6),(5.4,6.5),(4.6,6.5),(4.3,6)], "steel","-x",24)
k.lathe((-55,-22,152.3), [(4.32,6.1),(4.25,.2),(0,.2)],"dark","-x",24)

k.part("Engine", (0,0,0))
# 丸い発電部。外周の通風スリットと端面の鎧戸
k.cyl((-34,0,39),21,19,"gunmetal","x",seg=40,bevel=1)
for x in (-42,-28):
    collar((x,0,39),23,5,"green","x",40)
for i in range(36):
    a = 10*i
    v = rot(rx=a)
    box((-35,21.6*math.cos(math.radians(a)),39+21.6*math.sin(math.radians(a))),
        (10,1.8,1.35),"iron",.22,v,seg=1)
k.pipe_shell((-44.35,0,39),21,17.6,2.1,"green","x",40,.5)
k.lathe((-43.65,0,39),[(0,0),(18,0)],"dark","-x",40)
for i in range(-5,6):
    box((-44.65,0,39+3*i), (1.5,2*math.sqrt(18**2-(3*i)**2),2.6),
        "iron",.24,rot(ry=27),seg=1)
k.rivets_ring((-45.4,0,39),19.3,10,"-x",.85)

# クランク室と脚
box((-11.5,0,41),(29,42,46),"iron",4,seg=2)
for s in sides:
    d = (0,s,0)
    for x in (-36,-9):
        box((x,s*19,21),(9,9,13.6),"green",1)
        box((x,s*21,16.1),(12,9,4.2),"iron",.45)
        stud((x,s*23.5,21),d,1.2)
    k.cyl((-11,22*s,42),12.8,5,"gunmetal",d,seg=28,bevel=1.2)
    k.cyl((-11,25*s,42),7,5,"iron",d,seg=24,bevel=1)
    k.rivets_ring((-11,24.5*s,42),10.5,8,d,.9,"steel")
    line([(-19,21*s,30),(-19,26*s,29),(-14,28*s,27),(-4,28*s,28),
          (0,27*s,35),(0,26*s,54),(-5,25*s,58),(-12,18*s,63)],1.35,"iron")
    collar((0,26*s,50),2.15,3,n=6)
    # オイルフィルター
    box((-30,20*s,50),(11,9,6),"iron",1)
    k.cyl((-30,25*s,43),5.5,18,"brass",seg=20,bevel=1.6)
    for z in (36,50):
        collar((-30,25*s,z),6,1.6,"iron",n=20)
    k.cyl((-30,25*s,33.7),2.3,3,"iron",seg=6)
    line([(-30,25*s,51),(-30,25*s,56),(-27,25*s,59),(-20,24*s,60),(-20,17*s,66)],1.15)

# フィルターの締め金
for s in sides:
    collar((-30,25*s,48.5),5.8,.85,"brass",n=20)
    k.bolt((-30,25*s,32.2),"-z",1)
# 三連ヘッド、冷却フィン、吸気集合管
box((-18,0,67),(36,39,16),"gunmetal",3)
box((-18.5,0,81),(39,42,19),"iron",3)
fin = []
for j in range(4):
    for i in range(5):
        a = math.radians(j*90+i*22.5)
        fin.append(((19.5 if j in (0,3) else -19.5)+4*math.cos(a),
                    (18 if j < 2 else -18)+4*math.sin(a)))
for i in range(8):
    k.prism(fin,1.28,"steel",(-19,0,72+i*2.35),"z",.36)
for x in (-33,-19,-5):
    box((x,0,93),(13.7,40,12),"iron",3,seg=3)
    k.cyl((x,0,99),3.7,3.6,"brass",seg=8)
    line([(x,0,100),(x,0,105),(x,3,107),(x,9,107)],1.55)
    for s in sides:

        line([(x,17*s,72),(x,22*s,66),(x,22*s,63),(-15+(x+19)*.58,17*s,57)],1.5,"steel")
line([(-36,9,107),(-3,9,107)],2,"iron")
for x in (-33,-19,-5):
    collar((x,9,107),2.6,3.8,d="x")
# ヘッド背面のオイル戻し管
for s in sides:
    line([(-34,11*s,93),(-41,11*s,92),(-43,11*s,87),(-43,11*s,70),
          (-40,11*s,66),(-34,11*s,65)],1.25,"copper")
    for z in (71,85):
        collar((-43,11*s,z),1.9,2.6,n=6)
# クランク軸の端蓋と給油栓
for s in sides:
    d = (0,s,0)
    collar((-11,27.25*s,42),6.7,1.25,"steel",d,24)
    k.cyl((-11,28*s,42),4.8,1.8,"green",d,seg=20)
    k.bolt((-11,28.9*s,42),d,1.45)
    for x in (-33,-19,-5):
        box((x,s*19,94),(4.5,2.4,6),"iron",.55)
        stud((x,s*20.2,94),d,1.05)
    collar((-30,25*s,54),2,3,n=6)
# 排気管の差し込み口
box((-38,-21,96),(16,15,21),"green",2.5)
k.cyl((-40,-22,107.5),5.75,5,"iron",seg=24)
collar((-40,-22,107),6,2.2,n=24)

# 排気集合部の点検蓋
box((-38,-28.6,96),(12,1.2,15),"iron",.55)
box((-38,-29.2,96),(10.5,.8,13.5),"green",.35)
for x in (-42,-34):
    for z in (91,101):
        stud((x,-29.6,z),"-y",.8)
k.finish(views=[(30,17),(-70,12),(148,17),(-125,9)],target=(0,0,77),dist=439)
