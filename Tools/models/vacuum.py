"""業務用掃除機の延長管とブラシ。T 字口の基準点は (45, 0, 0)。"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit, Vector, rot, spline

k = Kit("Vacuum", 2048)
k.part("Body", (0,0,0))

# 延長管と二重のかしめ
k.cyl((-2.5,0,0),1.7,85,"steel","x",seg=40,bevel=.08)
for x,w in [(-20,1.85),(5,.95),(30,1.45),(-42,1.35)]:
    k.lathe((x,0,0),[(1.65,-w),(1.94,-w),(2.06,.17-w),(2.06,w-.17),
                     (1.94,w),(1.65,w)],"brass","x",40)
    for a in (-1,1):
        k.ring((x+a*(w-.29),0,0),2.05,.072,"brass","x",40,6)

# 調節ねじ
k.pipe_shell((-7,0,0),1.82,1.63,1.5,"steel","x",36,.06)
axis = Vector((0,.6,-.8))
base = Vector((-7,0,0))
k.cyl(base+axis*2.16,.72,1.55,"iron",axis,seg=12,bevel=.08)
k.cyl(base+axis*3.16,1.04,.9,"brass",axis,seg=8,bevel=.11)
k.bolt(base+axis*3.59,axis,.42,"steel")

# 後ろへ反る輪の握り。戻り側は真ちゅうのガード
def path(points):
    return [(x,0,z) for x,z in points]


k.tube(path([(-45,0),(-48,1),(-53,3.7),(-57,4),(-60,2),(-61,-2),
             (-60,-5),(-57,-6.4),(-49,-6.4),(-44,-5),(-41,0)]),
       1.04,"brass",step=.65,sides=20)
grip = spline(path([(-44.9,0),(-47,.6),(-53,3.7),(-56,4.1),(-58.5,3.3)]),.48)
k._sweep(grip,[1.73+min(i,len(grip)-1-i,5)*.088 for i in range(len(grip))],
         "rubber",28)
for i in range(4,len(grip)-3,2):
    k.ring(grip[i],2.13,.105,"rubber",grip[i+1]-grip[i-1],28,6)
for i in (0,-1):
    k.ring(grip[i],1.65,.13,"iron",grip[i]-grip[1 if i==0 else -2],28,8)
guard = spline(path([(-50,-6.4),(-46,-6.15),(-44,-5),(-42,-2)]),.4)
k._sweep(guard,[1.24]*len(guard),"rubber",20)
for i in range(2,len(guard)-2,2):
    k.ring(guard[i],1.225,.085,"rubber",guard[i+1]-guard[i-1],20,6)
k.ring(guard[0],1.2,.09,"brass",guard[1]-guard[0],24,6)

# ブラシ台と前傾した金属の縁
def cross(section, width, mat, y=0, bevel=.12):
    k.prism(section,width,mat,(45,y,0),"-y",bevel)


cross([(-3.65,-1),(3.6,-1),(3.15,.75),(2.55,1.2),(-3,1.2),
       (-3.65,.55)],28.4,"gunmetal",bevel=.24)
cross([(2.2,1.28),(3.15,1.28),(3.6,.86),(3.96,-.86),(3.36,-.94),
       (2.85,.82),(2.2,.9)],28.5,"brass")
k.box((42,0,.94),(1.1,28.6,.66),"brass",.2)
for s in (-1,1):
    cross([(-4,-2.45),(4,-2.45),(3.64,.85),(3.12,1.34),(-3.35,1.34),
           (-4,.6)],.85,"brass",s*14.4,.21)
    for x in (43.15,46.62):
        k.rivets_line((x,s*4,1.18),(x,s*13.32,1.18),3,"z",.16,"steel")
k.box((45,0,-1),(7.47,28.3,.55),"iron",.1)
for x in (42.25,47.97):
    k.bristles((x,0,-1.15),27.7,.9,1.85,720)

# 首の回転軸とフード
k.cyl((39.8,0,0),1.94,5,"gunmetal","y",seg=32,bevel=.25)
cross([(-5.45,-1.45),(-1.2,-.42),(1.85,1.05),(1.52,1.79),
       (-4.9,2)],4.65,"iron",bevel=.28)
k.box((44.1,0,1.31),(6.1,6.1,.55),"gunmetal",.24)
for s in (-1,1):
    k.bolt((39.8,2.45*s,0),(0,s,0),.76,"brass")

# 関節までの短い首
k.lathe((0,0,0),[(1.64,34.8),(1.87,35.1),(1.92,35.55),(1.92,38.8)],
        "gunmetal","x",32)
k.pipe_shell((35.5,0,0),2,1.8,.38,"iron","x",32,.06)
k.box((45,0,1.76),(2.1,3.45,.36),"gunmetal",.15)
k.box((45.7,0,1.94),(.22,2.85,.11),"steel",.05)
for s in (-1,1):
    k.box((45,s*14.83,-.56),(5.95,.12,2.35),"iron",.05)
    for x in (42.7,47.3):
        k.rivet((x,s*14.88,-.65),(0,s,0),.18,"brass")
    k.rivet((48.73,s*13.46,.12),(1,0,.21),.19,"iron")
k.box((48.78,0,-.91),(.41,28.34,.24),"steel",.09)

k.finish(views=[(150,25),(35,20),(-60,15),(90,5)], target=(-6,0,0), dist=213)
