"""床置きコンベア。長手方向は X、繰り返しピッチは 30 cm。"""
import math
import os
import sys

import bmesh
import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jipkit import Kit  # noqa: E402


class ConveyorKit(Kit):
    def _bake(self):
        # 原点で重なる可動部や継手の影を、繰り返す側板やベルトに焼き込まない。
        offsets = {"Collar": -40, "Ring": -40, "Cleat": 55, "Glass": 85}
        try:
            for name, x in offsets.items():
                self.parts[name]["obj"].location.x = x
            bpy.context.view_layer.update()
            super()._bake()
        finally:
            for name in offsets:
                self.parts[name]["obj"].location.x = 0
            bpy.context.view_layer.update()

    def _render(self, *args):
        # 展示時だけ継手を端に寄せ、ゲームの透明材を仮に再現する。
        glass = bpy.data.materials["K_glassdark"].node_tree
        shader = next(n for n in glass.nodes if n.type == "BSDF_PRINCIPLED")
        surface = shader.outputs[0].links[0].to_socket
        clear = glass.nodes.new("ShaderNodeBsdfTransparent")
        mix = glass.nodes.new("ShaderNodeMixShader")
        mix.inputs[0].default_value = 0.28
        glass.links.new(clear.outputs[0], mix.inputs[1])
        glass.links.new(shader.outputs[0], mix.inputs[2])
        glass.links.new(mix.outputs[0], surface)
        for name in ("Collar", "Ring"):
            self.parts[name]["obj"].location.x = -8
        self.parts["Cleat"]["obj"].location.x = 12
        copies = []
        for name in ("Seg", "Glass", "Cleat"):
            copy = self.parts[name]["obj"].copy()
            bpy.context.scene.collection.objects.link(copy)
            copy.location.x += 30
            copies.append(copy)
        try:
            super()._render(*args)
        finally:
            for copy in copies:
                bpy.data.objects.remove(copy, do_unlink=True)
            glass.links.new(shader.outputs[0], surface)
            glass.nodes.remove(mix)
            glass.nodes.remove(clear)
            for part in self.parts.values():
                part["obj"].location.x = 0


k = ConveyorKit("Conveyor", 2048)


def rail(profile, mat, side=1, caps=False):
    """同一の YZ 断面を両端に置く。断面は左下から上を経て右下へ。"""
    bm = bmesh.new()
    a, b = [[bm.verts.new((x, side*y, z)) for y, z in profile] for x in (0, 30)]
    for i in range(len(a) - 1):
        face = (a[i], b[i], b[i+1], a[i+1])
        bm.faces.new(face if side == 1 else face[::-1])
    if caps:
        inset = 0.08 if mat == "teal" else 0.04
        for x, direction in ((inset, -1), (30 - inset, 1)):
            verts = [bm.verts.new((x, side*y, z)) for y, z in profile[:-1]]
            bm.faces.new(verts if side*direction < 0 else verts[::-1])
    k._commit(bm, mat)


def stud(c, d, r):
    k.lathe(c, [(r, -0.06), (r, 0.14*r), (0.74*r, 0.48*r), (0, 0.63*r)],
            "brass", d, 8, 55)


k.part("Seg", (0, 0, 0))
rail([(-12.5, 10.8), (-12.5, 11.8), (-12.3, 12), (12.3, 12),
      (12.5, 11.8), (12.5, 10.8)], "belt")
rail([(-13.1, 10.85), (13.1, 10.85)], "dark")
rail([(13.1, 5), (-13.1, 5)], "gunmetal")
# 両端に薄い隔壁を引っ込めて置き、連結時の面の重なりを避ける。
for x in (0.12, 29.88):
    k.box((x, 0, 7.94), (0.18, 26.2, 5.98), "gunmetal", 0)
    k.box((x, 0, 11.36), (0.14, 24.98, 1.16), "belt", 0)

for s in (-1, 1):
    d = (0, s, 0)
    rail([(13, 4.5), (13, 17), (16, 17), (16, 4.5),
          (15.5, 4), (13.5, 4), (13, 4.5)], "teal", s, caps=True)
    rail([(12.85, 16.8), (12.85, 17.75), (13.1, 18), (16, 18),
          (16.25, 17.75), (16.25, 16.8), (16, 16.65), (12.85, 16.8)], "brass", s, caps=True)
    rail([(15.95, 5.2), (16.14, 5.1), (16.14, 4.7), (15.95, 4.6)], "brass", s)
    # 枠を側板に固定する帯と根元の金具
    k.box((0, s*16.18, 10.9), (1.94, 0.55, 12.8), "brass", 0.14)
    k.box((0, s*15.22, 18.12), (2, 2.55, 0.85), "brass", 0.14)
    for z in (6, 15.6):
        stud((0, s*16.43, z), d, 0.51)
    stud((0, s*15.55, 18.52), "z", 0.42)
    rail([(13.04, 13.2), (12.67, 13.38), (12.67, 13.94),
          (13.04, 14.12)], "iron", s)
    rail([(13.4, 17.95), (13.4, 18.35), (13.55, 18.52),
          (13.88, 18.52), (14, 18.38), (14, 17.95),
          (13.4, 17.95)], "brass", s, caps=True)
    for x in (3, 15, 27):
        for z in (6.4, 15.2):
            stud((x, s*(16.13 if x == 15 else 16), z), d, 0.39)
    # 軸受けと脚
    k.prism([(-2, -4.9), (2, -4.9), (2.85, -2), (2.85, 2),
             (2, 4.9), (-2, 4.9), (-2.85, 2), (-2.85, -2)],
            0.26, "teal", (15, s*16, 10.8), d, 0.09)
    k.lathe((15, s*16, 10.8), [(2.4, -0.1), (2.4, 0.2), (2.1, 0.38),
                               (0, 0.38)], "gunmetal", d, 16)
    k.lathe((15, s*16, 10.8), [(1.65, 0.34), (1.65, 0.58), (1.5, 0.72),
                               (0, 0.72)], "brass", d, 16)
    k.lathe((15, s*16, 10.8), [(1, 0.7), (1, 0.9), (0.9, 1), (0, 1)], "iron", d, 6)
    base = (15, s*13.8, 0)
    k.lathe(base, [(0, 0), (3, 0), (3, 0.72), (2.8, 0.92), (2, 0.92),
                   (1.7, 1.2), (1.7, 2), (1.5, 2.15), (0, 2.15)], "brass", seg=16)
    k.lathe(base, [(1.38, 2.1), (1.38, 3.6), (2, 3.95), (2, 4.7),
                   (0, 4.7)], "teal", seg=16)


def arch(half):
    return [(-y, z) for y, z in half] + half[::-1]


cover = arch([(13.5, 18), (11, 27), (9.8, 27.5)])
k.strip_prism(arch([(14.7, 17.9), (12.3, 27.35), (9.8, 28.7)]),
              arch([(13.42, 17.9), (10.94, 26.94), (9.76, 27.44)]),
              1.8, "brass", d="x", bevel=0.14)
for s in (-1, 1):
    stud((0, s*9.2, 28.67), "z", 0.5)
    stud((0, s*13.64, 22), (0, s, 0.25), 0.37)

k.part("Glass", (0, 0, 0))
rail(cover, "glassdark")

hub = (0, 0, 20)
k.part("Collar", hub)
k.lathe(hub, [(12.5, -6.85), (14.96, -6.85), (14.96, 6.85),
              (12.5, 6.85), (12.5, -6.85)], "gunmetal", "x", 48)
for s in (-1, 1):
    d = (s, 0, 0)
    k.lathe(hub, [(14.9, 3.12), (16.6, 3.12), (17, 3.52), (17, 6.65),
                  (16.55, 7.1), (13.7, 7.1), (13.5, 7.3), (13.5, 7.85),
                  (13.35, 8), (12.7, 8), (12.5, 7.8), (12.5, 6.85),
                  (12.8, 6.65)], "brass", d, 48)
    for i in range(10):
        a = math.tau * i / 10
        p = (s*7.1, 15.1*math.cos(a), 20 + 15.1*math.sin(a))
        k.lathe(p, [(1, -0.04), (1, 0.12), (0.86, 0.22), (0, 0.22)], "iron", d, 10)
        k.lathe(p, [(0.72, 0.2), (0.72, 0.67), (0.6, 0.79), (0, 0.79)], "brass", d, 6)

k.part("Ring", hub)
k.pipe_shell(hub, 16.6, 15, 6, "glow_red", "x", 48, 0.24)

k.part("Cleat", (0, 0, 12))
k.box((0, 0, 12.175), (2, 24, 0.35), "rubber", 0.12)

k.finish(views=[(38, 25), (-55, 32), (148, 20), (90, 7)], target=(22, 0, 16), dist=164)
