"""回収ドローン、カード貯蔵箱つきの着陸台、右前の回転翼。"""
import math
import os
import sys
import bmesh

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, Vector, rot

k = Kit("DroneBase", 2048)
O = (0, 0, 0)
B = "brass"
G = "gunmetal"
T = "teal"


def stud(p, d="z", r=.4, m=B):
    k.lathe(p, [(r, -.14*r), (r, .26*r), (.68*r, .59*r), (0, .59*r)], m, d, 8)


def radial(a, r, z):
    return rot(rz=a) @ Vector((r, 0, z))


def bar(a, b, radius, mat, end=None, seg=12):
    a, b = Vector(a), Vector(b)
    k.lathe(a, [(0, 0), (radius, 0), (end or radius, (b-a).length),
                (0, (b-a).length)], mat, b-a, seg)


def lamp(c, d, w, h):
    k.slab(c, d, w, h, 1.6, G, .48)
    k.frame(k.on(c, d, w=.95), d, w, h, .5, .85, B, .16)
    k.slab(k.on(c, d, w=.84), d, w-.96, h-.96, .35, "glow_amber", .12)
    for i in (-1, 0, 1):
        k.slab(k.on(c, d, i*(w-1)/4, 0, 1.07), d, .16, h-.8, .18, "iron", 0)


k.part("Base", O)
# 着陸台。外周は上下のリムの間に臙脂の象嵌を挟む。
k.lathe(O, [(0, .6), (51, .6), (53, 1), (53, 2.5), (52.6, 2.7),
            (52.6, 6.9), (53, 7), (53, 8.3), (51, 10.35),
            (47.6, 10.35), (47, 9.4), (0, 9.4)], T, seg=64)
k.lathe(O, [(52.5, 2.6), (52.86, 2.7), (52.86, 6.9), (52.5, 7)], "maroon", seg=64)
for z in (2.55, 6.98):
    k.lathe(O, [(52.65,z-.16), (53.1,z-.12), (53.1,z+.12), (52.65,z+.16)], B, seg=64)
k.lathe(O, [(51.65, 9.6), (51.1, 10.4), (50.8, 10.5),
            (48, 10.5), (47.45, 10.18), (47.25, 9.5)], B, seg=64)
k.lathe(O, [(47.4,9.3), (47.4,10.22), (47,10.4), (0,10.4)], "belt", seg=64)
for r, w in ((45,1.8), (20,2.7), (6,.42)):
    k.lathe(O, [(r,10.28), (r,10.48), (r-w,10.48), (r-w,10.28)], B, seg=64)
for i in range(32):
    a = i*11.25
    if 148 < a < 212:
        continue
    stud(radial(a,44.1,10.47), r=.32, m="iron")
    if i%2 == 0:
        stud(radial(a,18.6,10.47), r=.31, m="iron")

supports = [s*a for s in (-1,1) for a in (21, 65, 110, 147)]
for a in supports:
    R = rot(rz=a)
    n = radial(a,1,0)
    k.box(radial(a,53, .65), (7.65, 8.8, 1.3), B, .42, R)
    k.box(radial(a,53, 4.65), (4.3, 6.8, 7.7), T, .55, R)
    k.box(radial(a,55, 4.85), (.85, 5.7, 7.4), B, .22, R, 1)
    k.box(radial(a,55.4, 4.8), (.5, 4.8, 6.7), T, .22, R, 1)
    for z in (2.3,7.25):
        stud(radial(a,55.67,z), n, .5)
for i in range(-31,32):
    a = i*4.5
    if min(abs(a-b) for b in supports)<5.5:
        continue
    k.diamond(radial(a,52.85,4.8), radial(a,1,0), 3.2,3.65,B,.29)
for a in (-135,-45,45,135):
    lamp(radial(a,51.69,8.47), radial(a,1,.82), 10, 2.9)

# 箱の上半分は後部の回転翼を避けて前角を切る。
k.box((-62,0,14.4), (49.8,49.6,28.8), T, 1.1)
k.box((-62,0,1), (50,50,2), G, .6)
outline = [(-86.94,-24.92),(-40.8,-24.92),(-37,-12),(-37,12),(-40.8,24.92),(-86.94,24.92)]
for z, h, m, b in ((33.6,10.4,T,.6),(38.9,.62,G,.15),(39.6,1,B,.26),(40.59,1.58,T,.72)):
    k.prism(outline,h,m,(0,0,z),"z",b,up=(0,1,0))
k.box((-64,0,41.39),(39,42,1.22),T,.65)
k.frame((-64,0,41.58),"z",43,40,1.2,.8,B,.04)
for s in (-1,1):
    y = s*23.4
    k.box((-85.4,y,20), (3.2,3.2,37.4),B,.45)
    k.box((-39,y,15), (4,3.2,27.6),B,.5)
    k.box((-42,y,33.5), (3,3.2,10.4),B,.4)
    for x in (-85.4,-39):
        for z in (4,15,26):
            stud((x,s*25,z),(0,s,0),.55,"iron")
    k.box((-86.5,14*s,38), (1,6,6), B,.3)
    k.cyl((-87,14*s,39),1.1,7.5,B,"y",seg=12)
    k.box((-82,14*s,41.6),(9,5,.78),B,.25)
    stud((-80.6,14*s,41.74),r=.43,m=G)
    for x in (-76,-70,-64,-58,-52,-46):
        stud((x,19.7*s,41.82),r=.30,m=G)
    k.frame((-62,24.77*s,20),(0,s,0),37,32,1,.6,"iron",.15)
    for x in (-79,-68,-56,-45):
        stud((x,24.91*s,36),(0,s,0),.45)

k.louvers((-62,-25.4,22),"-y",24,14,6,T,depth=1.7)
k.frame((-62,-25.4,22),"-y",26,16,1.2,1.4,B,.21,3,.4)
# 計器はゲーム側で点灯するので奥板のみ。
for s in (-1,1):
    k.slab((-36.93,7.8*s,34),"x",4.5,5,.5,"iron",.22)
    k.slab((-36.54,7.8*s,34),"x",2.4,6,.69,B,.25)
    stud((-36.21,7.8*s,32),"x",.52,G)
for y in (-17,-9,0,9,17):
    stud((-37.1,y,13.5),"x",.48)
k.frame((-36,0,24),"x",42,6.5,.95,2.1,B,.24,4,.29)
k.slab((-36.86,0,24),"x",41,5.4,.44,"glassdark",0)
k.lathe((-36,0,36), [(4,-1.4),(4.2,.2),(3.85,1),(3,1),(3,-1.15)],B,"x",32)
k.slab((-36.85,0,36),"x",6.1,6.1,.43,"dark",.14)
k.lathe((-87,0,20),[(12.5,-.4),(13,0),(13,2),(12.4,2.6),(10.8,2.6),
                    (10.8,7),(12,7),(12,9.5),(11.5,10),(9,10),(8.7,9.6),(8.7,0)],B,"-x",40)
k.lathe((-87,0,20),[(8.9,.3),(0,.3)],"dark","-x",32)
for i in range(10):
    a = math.pi*i/5
    stud((-89.6,11.9*math.cos(a),20+11.9*math.sin(a)),"-x",.62,"iron")

# アンテナと配電箱
k.lathe((-50,20,42),[(3,-.5),(3,1),(2,1.6),(2,4),(1,5),(.75,8),(.42,8),(.22,37),(0,37)],B,seg=16)
k.ellipsoid((-50,20,79.3),(.7,.7,.7),B,12,8)
k.box((-60,29,19),(17,9,13),B,1)
k.slab((-60,33.5,19),"y",15,11,.65,"iron",.3)
for s in (-1,1):
    for z in (15,23):
        stud((-60+s*6.3,33.84,z),"y",.48)
    x = -60+s*2.6
    k.cyl((x,34,19),1.85,3.6,B,"y",seg=10)
    k.tube([(x,35,19),(x,39,18),(x+4,41,10),(x+11,40,5),
            (-44,37+s*1.6,4),(-40,32+s*1.6,4)],.94,"rubber",sides=10)


k.part("Drone", (0,0,16))
# 機体と天板
k.lathe(O, [(0,17),(7,17),(10,18),(12,20.5),(13,24),(13,27),
            (12.5,29),(11,31),(8,33),(5,34),(0,34)],T,seg=40)
for z,r in ((21,12.35),(27,13.22)):
    k.lathe(O,[(r-.65,z-.44),(r,z-.36),(r,z+.36),(r-.6,z+.5)],B,seg=40)
# 天板を胴の曲面に沿わせるため、長手方向に分割して曲げる。
def cover(length, width, top, bottom, mat):
    bm = bmesh.new()
    prev = None
    for i in range(-8,9):
        x = i*length/16
        w = width/2 - (.6 if abs(i)==8 else 0)
        z = top - .024*x*x
        row = [bm.verts.new((x,y,h)) for y,h in
               ((-w,bottom-.024*x*x),(w,bottom-.024*x*x),(w,z-.16),
                (w-.16,z),(-w+.16,z),(-w,z-.16))]
        if prev:
            for j in range(6):
                bm.faces.new((prev[j-1],prev[j],row[j],row[j-1]))
        else:
            bm.faces.new(row)
        prev = row
    bm.faces.new(row[::-1])
    bmesh.ops.recalc_face_normals(bm,faces=bm.faces[:])
    k._commit(bm,mat)

cover(19,13,34.22,31,G)
cover(18,11.8,34.55,34,B)
cover(17.2,11,34.84,34.43,T)

k.diamond((0,0,34.88),"z",4.8,6,B,.35)
for s in (-1,1):
    for x in (-7,7):
        stud((x,s*4,33.65),(x*.048,0,1))
    k.box((11,10.9*s,22.3),(8,7.2,5.4),T,.95)
    lamp((15.2,10.9*s,22.3),"x",6,4.4)
    k.slab((16.29,10.9*s,22.3),"x",5.3,.18,.15,"iron",0)
k.box((11,0,26),(6,14,7.5),T,1.25,seg=3)
k.frame((14.14,0,26),"x",13,6.7,.82,1.42,B,.26)
k.grille((14.52,0,26),"x",11.7,5.3,1.25,.11,"iron")
for z in (25.1,26.9):
    k.box((14.79,0,z),(.24,11.55,.24),"steel",.05,seg=1)
for s in (-1,1):
    for z in (23.15,28.85):
        stud((14.84,5.96*s,z),"x",.29,"iron")

# 胴側面のリブと後部の排熱口
for s in (-1,1):
    for x in (-3,0,3):
        path = []
        for r,z in ((13,27),(12.5,29),(11,31),(8,33),(5,34)):
            path.append((x,s*math.sqrt(r*r-x*x),z))
        k.tube(path,.14,"iron",sides=7,step=.8)
    for z in (21,27):
        for a in range(64,122,14):
            n = radial(s*a,1,0)
            stud(radial(s*a,12.29 if z==21 else 13.16,z),n,.26)
k.box((-11.7,0,25),(3.4,11,6),T,.8)
k.louvers((-13.65,0,25),"-x",9,4,4,"iron",depth=.95)
k.frame((-13.65,0,25),"-x",10,5,.57,.9,B,.14)

# アーム、モーター、ガード
for a in (45,135,225,315):
    n = radial(a,1,0)
    c = Vector((24*round(n.x),24*round(n.y),0))
    p,q = radial(a,10,24.5), c+Vector((0,0,28))
    bar(p,q,2.65,T,1.6,16)
    for t in (.14,.22,.74,.87):
        v = p.lerp(q,t)
        bar(v,v+(q-p)*.052,2.86-t,B,seg=16)
    k.lathe(c,[(0,21.4),(1,21.5),(1.4,22.5),(2,23),(2,26),(2.55,26.5),
               (2.55,30.8),(2.1,31.2),(2.1,34),(.9,34),(.9,35.5),(0,35.5)],"iron",seg=20)
    for z in (24.3,32.7):
        k.lathe(c,[(1.9,z-1.18),(2.32,z-.87),(2.32,z+.87),(1.94,z+1.18)],"red",seg=20)
    for z in (22.8,25.56,31.42,33.92):
        k.lathe(c,[(1.8,z-.22),(2.24,z-.16),(2.24,z+.16),(1.8,z+.22)],B,seg=20)
    k.pipe_shell(c+Vector((0,0,34)),15,14.2,2.3,B,seg=44,bevel=.17)
    for angle in (a+60,a+180,a+300):
        v = radial(angle,1,0)
        bar(c+v*1.7+Vector((0,0,29)),c+v*14.62+Vector((0,0,33.45)),.51,"iron",seg=8)
        stud(c+v*14.95+Vector((0,0,33.7)),v,.42)
    leg = radial(a,16,12.4)
    bar(radial(a,9.4,21),leg,1.15,"iron",.79)
    k.lathe(leg, [(0,-1.4),(2,-1.4),(2,-.45),(1.65,0),(1,1),(0,1)],"rubber",seg=14)
    bar(leg,leg+Vector((0,0,.8)),1.6,B)

# 吸口のブラシと蛇腹
k.cyl((6,0,16.54),3.1,4.8,B,seg=18)
k.box((6,0,14.7),(9,19,2.6),B,.95)
k.box((6,0,13.5),(8,17.5,.8),G,.25)
for y in (-8,-4,0,4,8):
    stud((10.49,y,14.7),"x",.32,"iron")
k.bristles((6,0,13.45),16.8,7,2.45,360,r=rot(rx=180,rz=90))
for s in (-1,1):
    bar((0,11*s,22),(0,13.1*s,21),1.58,B,1.45)
    k.hose([(0,11*s,22),(-1,15*s,20),(-1,16*s,15),
            (3,14*s,13.4),(6,9*s,14.7)],1.28,pitch=1.05,depth=.22,sides=10)
    k.cyl((6,9.3*s,14.7),1.5,1.6,B,"y",seg=12)

# 翼断面の迎角を根元から先端に向かって浅くする。
k.part("Rotor",(24,24,35.5))
hub = Vector((24,24,35.5))
k.lathe(hub,[(0,-.65),(1.9,-.65),(2.1,-.4),(2.1,.52),(1.6,1.05),
             (.92,1.31),(0,1.36)],B,seg=24)
stud(hub+Vector((0,0,1.29)),r=.74,m="steel")
for yaw in (0,120,240):
    bm = bmesh.new()
    prev = None
    for radius, sweep, width, tilt in ((1,0,.8,32),(3,.1,1,29),(6,.25,1.48,22),
            (9,0,1.82,16),(11.8,-.65,1.62,12),(13,-1,1,9),(13.43,-1.08,.29,7)):
        row = []
        for u,v in ((-1,0),(-.6,.16),(.27,.24),(.87,.15),(1,0),(.35,-.085),(-.6,-.08)):
            local = Vector((radius,sweep,0))+rot(rx=tilt) @ Vector((0,u*width,v))
            row.append(bm.verts.new(hub+rot(rz=yaw) @ local))
        if prev:
            for j in range(len(row)):
                bm.faces.new((prev[j-1],prev[j],row[j],row[j-1]))
        else:
            bm.faces.new(row)
        prev = row
    bm.faces.new(row[::-1])
    bmesh.ops.recalc_face_normals(bm,faces=bm.faces[:])
    k._commit(bm,G,55)

# 書き出し前に、着陸時の床と回転範囲を検査する（Kit 内部の Y は反転）。
def vertices(part):
    for obj in k.parts[part]["objs"]:
        for v in obj.data.vertices:
            yield v.co


assert abs(min(v.z for v in vertices("Drone")) - 11) < .001
assert max(math.hypot(v.x-24, v.y+24) for v in vertices("Rotor")) <= 13.5
assert sum(len(face.vertices)-2 for part in k.parts.values()
           for obj in part["objs"] for face in obj.data.polygons) <= 70000
k.finish(views=[(5,17),(-33,31),(153,24),(69,21)],target=(-17,0,26),dist=295)
