"""
Joker in the Pack - 装置モデルの共通部品 (Blender 5.3 の Python)。

使い方 (1 つのモデル = 1 つのスクリプト):
    blender -b --factory-startup -P Tools/models/collector.py -- preview   # 手早い見本の絵だけ
    blender -b --factory-startup -P Tools/models/collector.py -- bake      # 絵 + テクスチャを焼いて FBX を書き出す

座標は **ゲーム (UE) と同じ**: 単位 cm、+X = 装置の前、+Y = 右、+Z = 上。
Blender は右手系なので、部品を作る時点で Y を裏返している (スクリプトを書く側は気にしなくてよい)。

書き出すもの (RawAssets/Models/<名前>/):
    SM_<名前>_<部品>.fbx     動く部品ごとに 1 つ。原点 = その部品の pivot
    T_<名前>_BC.png          色 (sRGB)
    T_<名前>_N.png           凹凸 (DirectX 向き)
    T_<名前>_ORM.png         R = 影 (AO), G = ざらつき, B = 金属, A = 光る所
"""
import json
import math
import os
import random
import sys
import time

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils import noise as mnoise

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT_ROOT = os.path.join(REPO, "RawAssets", "Models")
PREVIEW_ROOT = os.environ.get("JIP_PREVIEW_DIR", os.path.join(REPO, "Saved", "ModelPreview"))


def _mode():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    return args[0] if args else "preview"


# ============================================================================
# 素材 (手続き的に作って、最後に 1 枚のテクスチャへ焼く)
# ============================================================================
# 塗装: 角がはげて下の金属が見え、くぼみに汚れがたまる
PAINT = {
    "teal": (0.052, 0.150, 0.160),
    "green": (0.028, 0.075, 0.045),
    "purple": (0.095, 0.028, 0.155),
    "red": (0.210, 0.014, 0.020),
    "orange": (0.480, 0.110, 0.018),
    "tealbin": (0.020, 0.180, 0.170),
    "maroon": (0.060, 0.008, 0.010),
    "black": (0.016, 0.016, 0.018),
    "amber": (0.520, 0.230, 0.020),
}
# 金属: 色, ざらつき, 汚れの色
METAL = {
    "brass": ((0.560, 0.370, 0.140), 0.30, (0.090, 0.050, 0.020)),
    "copper": ((0.560, 0.240, 0.120), 0.32, (0.070, 0.030, 0.015)),
    "steel": ((0.400, 0.395, 0.385), 0.34, (0.060, 0.052, 0.045)),
    "iron": ((0.110, 0.108, 0.108), 0.46, (0.030, 0.022, 0.016)),
    "gunmetal": ((0.055, 0.056, 0.062), 0.42, (0.018, 0.014, 0.011)),
}
# 革: 色, 擦れて明るくなった色
LEATHER = {
    "leather": ((0.017, 0.016, 0.017), (0.085, 0.078, 0.072)),
    "leatherdark": ((0.120, 0.050, 0.020), (0.300, 0.150, 0.070)),
}
# 織物: 糸の色 2 つ
WOOL = {
    "wool": ((0.040, 0.041, 0.046), (0.072, 0.073, 0.080)),
    "lining": ((0.060, 0.012, 0.016), (0.130, 0.030, 0.036)),
}
# そのほか: 色, ざらつき, 凹凸の強さ, 凹凸の細かさ (1/cm)
PLAIN = {
    "rubber": ((0.016, 0.016, 0.017), 0.62, 0.10, 3.0),
    "belt": ((0.014, 0.014, 0.015), 0.74, 0.35, 5.0),
    "bristle": ((0.020, 0.016, 0.013), 0.85, 0.10, 2.0),
    "paper": ((0.560, 0.430, 0.260), 0.80, 0.06, 1.5),
    "card": ((0.700, 0.680, 0.620), 0.55, 0.03, 1.0),
    "cardred": ((0.420, 0.015, 0.020), 0.55, 0.03, 1.0),
    "cardblue": ((0.020, 0.060, 0.330), 0.55, 0.03, 1.0),
    "cardgreen": ((0.010, 0.190, 0.070), 0.55, 0.03, 1.0),
    "cardblack": ((0.012, 0.012, 0.014), 0.55, 0.03, 1.0),
    "dial": ((0.640, 0.570, 0.430), 0.45, 0.02, 1.0),
    "dark": ((0.006, 0.006, 0.007), 0.85, 0.05, 1.0),
    "glassdark": ((0.010, 0.012, 0.014), 0.08, 0.00, 1.0),
    "feltgoldline": ((0.260, 0.120, 0.020), 0.95, 0.10, 9.0),
    "thread": ((0.006, 0.006, 0.014), 0.80, 0.10, 6.0),
    "fang": ((0.720, 0.690, 0.640), 0.60, 0.02, 1.0),
    "redbutton": ((0.450, 0.010, 0.010), 0.25, 0.00, 1.0),
    "greenbutton": ((0.020, 0.260, 0.050), 0.25, 0.00, 1.0),
}
# 起毛の布: 根元寄りの色, 毛先の色
FUZZ = {
    "boa": ((0.020, 0.024, 0.058), (0.088, 0.100, 0.190)),          # ぬいぐるみ: 紺のボア
    "feltgold": ((0.420, 0.190, 0.022), (0.860, 0.500, 0.120)),     # 金茶の布
}
# 自分で光る所 (色, 明るさの割合 0..1)
GLOW = {
    "glow_amber": ((1.000, 0.480, 0.080), 1.0),
    "glow_red": ((1.000, 0.030, 0.015), 1.0),
    "eyeblack": ((0.006, 0.005, 0.008), 0.10, 0.45),   # 刺しゅうの目 (3 つめ = ざらつき)
    "eyeamber": ((0.800, 0.360, 0.025), 1.0, 0.55),
    "glow_warm": ((0.900, 0.700, 0.400), 0.35),
}


class _Nodes:
    """ノードを短く書くための道具"""

    def __init__(self, mat):
        self.t = mat.node_tree
        self.t.nodes.clear()

    def add(self, kind, **props):
        n = self.t.nodes.new(kind)
        for k, v in props.items():
            setattr(n, k, v)
        return n

    def put(self, sock, v):
        if isinstance(v, bpy.types.NodeSocket):
            self.t.links.new(v, sock)
        elif isinstance(v, tuple) and len(v) == 3 and sock.type == "RGBA":
            sock.default_value = (*v, 1.0)
        else:
            sock.default_value = v

    def math(self, op, a, b=0.0, clamp=False):
        n = self.add("ShaderNodeMath", operation=op, use_clamp=clamp)
        self.put(n.inputs[0], a)
        if len(n.inputs) > 1:
            self.put(n.inputs[1], b)
        return n.outputs[0]

    def ramp(self, v, lo, hi, a=0.0, b=1.0):
        n = self.add("ShaderNodeMapRange", interpolation_type="SMOOTHSTEP", clamp=True)
        for i, x in enumerate((v, lo, hi, a, b)):
            self.put(n.inputs[i], x)
        return n.outputs[0]

    def mix(self, f, a, b):
        n = self.add("ShaderNodeMix", data_type="RGBA")
        self.put(n.inputs[0], f)
        self.put(n.inputs[6], a)
        self.put(n.inputs[7], b)
        return n.outputs[2]

    def mixf(self, f, a, b):
        n = self.add("ShaderNodeMix", data_type="FLOAT")
        self.put(n.inputs[0], f)
        self.put(n.inputs[2], a)
        self.put(n.inputs[3], b)
        return n.outputs[0]

    def noise(self, scale, detail=3.0, rough=0.55, stretch=None, offset=0.0):
        tc = self.add("ShaderNodeTexCoord")
        mp = self.add("ShaderNodeMapping")
        self.put(mp.inputs["Vector"], tc.outputs["Object"])
        mp.inputs["Location"].default_value = (offset, offset * 0.7, offset * 1.3)
        mp.inputs["Scale"].default_value = stretch or (1.0, 1.0, 1.0)
        n = self.add("ShaderNodeTexNoise")
        self.put(n.inputs["Vector"], mp.outputs[0])
        n.inputs["Scale"].default_value = scale
        n.inputs["Detail"].default_value = detail
        n.inputs["Roughness"].default_value = rough
        return n.outputs[0]

    def edge(self, radius):
        """角 (出っぱった所) ほど 1 に近い"""
        bev = self.add("ShaderNodeBevel", samples=6)
        bev.inputs["Radius"].default_value = radius
        geo = self.add("ShaderNodeNewGeometry")
        d = self.add("ShaderNodeVectorMath", operation="DOT_PRODUCT")
        self.put(d.inputs[0], bev.outputs[0])
        self.put(d.inputs[1], geo.outputs["Normal"])
        return self.math("SUBTRACT", 1.0, d.outputs["Value"], clamp=True)

    def cavity(self, dist):
        """くぼみほど 1 に近い"""
        ao = self.add("ShaderNodeAmbientOcclusion", samples=8)
        ao.inputs["Distance"].default_value = dist
        return self.math("SUBTRACT", 1.0, ao.outputs["AO"], clamp=True)

    def bump(self, height, strength, dist=0.1):
        b = self.add("ShaderNodeBump")
        b.inputs["Strength"].default_value = strength
        b.inputs["Distance"].default_value = dist
        self.put(b.inputs["Height"], height)
        return b.outputs[0]


def _make_material(name):
    mat = bpy.data.materials.new("K_" + name)
    try:
        mat.use_nodes = True
    except Exception:  # noqa: BLE001  (新しい版では常に有効)
        pass
    n = _Nodes(mat)
    normal = None
    glow = 0.0
    if name in PAINT:
        c = PAINT[name]
        big = n.noise(0.05, 4.0)
        mid = n.noise(0.35, 6.0, 0.65, offset=13.0)
        fine = n.noise(2.2, 3.0, 0.6, offset=5.0)
        # 塗装のむら
        col = n.mix(n.ramp(big, 0.35, 0.68), tuple(x * 0.72 for x in c), tuple(min(1.0, x * 1.22) for x in c))
        col = n.mix(n.ramp(fine, 0.35, 0.75, 0.0, 0.25), col, tuple(min(1.0, x * 1.6 + 0.01) for x in c))
        # くぼみの汚れ
        cav = n.cavity(5.0)
        dirt = n.math("MULTIPLY", n.ramp(cav, 0.15, 0.75), n.ramp(mid, 0.25, 0.6, 0.45, 1.0), clamp=True)
        col = n.mix(n.math("MULTIPLY", dirt, 0.75), col, (0.018, 0.013, 0.009))
        # 角の塗装はげ + まばらな欠け
        e = n.edge(0.55)
        wear = n.ramp(n.math("ADD", n.math("MULTIPLY", e, 5.0), n.math("MULTIPLY", n.math("SUBTRACT", mid, 0.5), 2.2)), 0.34, 0.46)
        chips = n.math("MULTIPLY", n.ramp(mid, 0.615, 0.64), n.ramp(big, 0.44, 0.58))
        wear = n.math("MAXIMUM", wear, chips, clamp=True)
        metal_col = n.mix(n.ramp(fine, 0.4, 0.65), (0.120, 0.095, 0.075), (0.360, 0.330, 0.290))
        col = n.mix(wear, col, metal_col)
        rough = n.mixf(wear, n.mixf(dirt, n.ramp(mid, 0.3, 0.7, 0.34, 0.52), 0.85), 0.40)
        metal = n.math("MULTIPLY", wear, 0.9)
        h = n.math("SUBTRACT", n.math("MULTIPLY", fine, 0.25), n.math("MULTIPLY", wear, 0.8))
        normal = n.bump(h, 0.35, 0.05)
    elif name in METAL:
        c, r, dirtc = METAL[name]
        big = n.noise(0.09, 4.0)
        mid = n.noise(0.55, 5.0, 0.62, offset=31.0)
        brush = n.noise(1.5, 3.0, 0.6, stretch=(0.25, 1.0, 3.5))
        col = n.mix(n.ramp(big, 0.32, 0.68), tuple(x * 0.62 for x in c), tuple(min(1.0, x * 1.15) for x in c))
        e = n.edge(0.45)
        col = n.mix(n.ramp(e, 0.02, 0.22, 0.0, 0.6), col, tuple(min(1.0, x * 1.45 + 0.02) for x in c))
        cav = n.cavity(3.0)
        dirt = n.math("MULTIPLY", n.ramp(cav, 0.10, 0.62), n.ramp(mid, 0.30, 0.62, 0.5, 1.0), clamp=True)
        spots = n.math("MULTIPLY", n.ramp(mid, 0.58, 0.72), 0.55)
        dirt = n.math("MAXIMUM", n.math("MULTIPLY", dirt, 0.85), spots, clamp=True)
        col = n.mix(dirt, col, dirtc)
        rough = n.mixf(dirt, n.ramp(brush, 0.3, 0.7, r * 0.8, r * 1.25), 0.78)
        metal = n.mixf(dirt, 1.0, 0.35)
        normal = n.bump(n.math("ADD", n.math("MULTIPLY", brush, 0.3), n.math("MULTIPLY", mid, 0.35)), 0.22, 0.05)
    elif name in LEATHER:
        c, worn = LEATHER[name]
        big = n.noise(0.22, 4.0)
        crease = n.noise(0.9, 5.0, 0.65, offset=17.0)
        grain = n.noise(6.5, 3.0, 0.6, offset=3.0)
        col = n.mix(n.ramp(big, 0.35, 0.68), tuple(x * 0.75 for x in c), tuple(x * 1.3 for x in c))
        e = n.edge(0.35)
        rub = n.math("MULTIPLY", n.ramp(n.math("ADD", n.math("MULTIPLY", e, 4.0), n.math("MULTIPLY", n.math("SUBTRACT", crease, 0.5), 1.2)), 0.12, 0.55), 0.55)
        col = n.mix(rub, col, worn)
        col = n.mix(n.math("MULTIPLY", n.ramp(crease, 0.60, 0.72), 0.12), col, worn)
        cav = n.cavity(1.6)
        col = n.mix(n.ramp(cav, 0.15, 0.85, 0.0, 0.75), col, tuple(x * 0.18 for x in c))
        rough = n.ramp(big, 0.3, 0.7, 0.42, 0.58)
        metal = 0.0
        normal = n.bump(n.math("ADD", n.math("MULTIPLY", grain, 0.35), n.math("MULTIPLY", crease, 0.45)), 0.30, 0.10)
    elif name in WOOL:
        a, b = WOOL[name]
        fib = n.noise(9.0, 3.0, 0.6)
        big = n.noise(0.3, 3.0)
        col = n.mix(n.ramp(fib, 0.36, 0.66), a, b)
        col = n.mix(n.ramp(big, 0.35, 0.7, 0.0, 0.3), col, tuple(x * 0.6 for x in a))
        cav = n.cavity(2.2)
        col = n.mix(n.ramp(cav, 0.2, 0.9, 0.0, 0.7), col, tuple(x * 0.25 for x in a))
        rough, metal = 0.94, 0.0
        normal = n.bump(fib, 0.35, 0.08)
    elif name in FUZZ:
        # 起毛の布の地 (毛は fur() で生やして、_bake_fur が表面の絵として焼き付ける)
        c = FUZZ[name][0]
        big = n.noise(0.5, 2.0)
        col = n.mix(n.ramp(big, 0.35, 0.65), tuple(x * 0.50 for x in c), tuple(x * 0.62 for x in c))
        rough, metal = 0.97, 0.0
    elif name in GLOW:
        c, glow = GLOW[name][:2]
        col, rough, metal = c, (GLOW[name][2] if len(GLOW[name]) > 2 else 0.35), 0.0
    else:
        c, r, bs, scale = PLAIN[name]
        big = n.noise(0.25, 4.0)
        fine = n.noise(scale, 5.0, 0.7, offset=3.0)
        col = n.mix(n.ramp(big, 0.3, 0.7), tuple(x * 0.75 for x in c), tuple(min(1.0, x * 1.25) for x in c))
        if bs > 0.25:
            col = n.mix(n.ramp(fine, 0.35, 0.7), tuple(x * 0.55 for x in c), tuple(min(1.0, x * 1.5 + 0.004) for x in c))
        cav = n.cavity(2.5)
        col = n.mix(n.ramp(cav, 0.2, 0.9, 0.0, 0.65), col, tuple(x * 0.25 for x in c))
        rough, metal = r, 0.0
        if bs > 0.0:
            normal = n.bump(fine, bs, 0.08)

    def value(v):
        if isinstance(v, bpy.types.NodeSocket):
            return v
        s = n.add("ShaderNodeValue")
        s.outputs[0].default_value = v
        return s.outputs[0]

    out = n.add("ShaderNodeOutputMaterial")
    bsdf = n.add("ShaderNodeBsdfPrincipled")
    n.put(bsdf.inputs["Base Color"], col)
    n.put(bsdf.inputs["Roughness"], rough)
    n.put(bsdf.inputs["Metallic"], metal)
    if normal is not None:
        n.put(bsdf.inputs["Normal"], normal)
    if glow > 0.0:
        n.put(bsdf.inputs["Emission Color"], col)
        bsdf.inputs["Emission Strength"].default_value = 6.0 * glow

    em_c = n.add("ShaderNodeEmission")
    n.put(em_c.inputs["Color"], col)
    comb = n.add("ShaderNodeCombineColor")
    ao = n.add("ShaderNodeAmbientOcclusion", samples=12)
    ao.inputs["Distance"].default_value = 14.0
    n.put(comb.inputs[0], ao.outputs["AO"])
    n.put(comb.inputs[1], value(rough))
    n.put(comb.inputs[2], value(metal))
    em_o = n.add("ShaderNodeEmission")
    n.put(em_o.inputs["Color"], comb.outputs[0])
    em_g = n.add("ShaderNodeEmission")
    em_g.inputs["Color"].default_value = (glow, glow, glow, 1.0)
    img = n.add("ShaderNodeTexImage")
    img.name = "BAKE"
    surf = out.inputs["Surface"]
    n.t.links.new(bsdf.outputs[0], surf)
    mat["jip"] = 1
    _SHADERS[mat.name] = {"shade": bsdf, "bc": em_c, "orm": em_o, "glow": em_g, "out": surf, "img": img}
    return mat


_SHADERS = {}


def _material(name):
    m = bpy.data.materials.get("K_" + name)
    return m if m else _make_material(name)


def _use(shader):
    for mname, s in _SHADERS.items():
        bpy.data.materials[mname].node_tree.links.new(s[shader].outputs[0], s["out"])


# ============================================================================
# 形の道具
# ============================================================================
def V(*a):
    return Vector(a[0]) if len(a) == 1 else Vector(a)


AXES = {"x": (1, 0, 0), "-x": (-1, 0, 0), "y": (0, 1, 0), "-y": (0, -1, 0), "z": (0, 0, 1), "-z": (0, 0, -1)}


def _dir(d):
    return Vector(AXES[d] if isinstance(d, str) else d).normalized()


def basis(d, up=(0, 0, 1)):
    """向き d の面の座標系 (u = 面の横, v = 面の上, n = d) を 3x3 の行列で返す"""
    n = _dir(d)
    upv = Vector(up)
    if abs(n.dot(upv.normalized())) > 0.995:
        upv = Vector((1, 0, 0))
    u = upv.cross(n).normalized()
    v = n.cross(u).normalized()
    return Matrix((u, v, n)).transposed()


def rot(rx=0.0, ry=0.0, rz=0.0):
    """度。x → y → z の順に回す"""
    return (Matrix.Rotation(math.radians(rz), 3, "Z") @ Matrix.Rotation(math.radians(ry), 3, "Y") @ Matrix.Rotation(math.radians(rx), 3, "X"))


def spline(points, step=1.5):
    """制御点を通るなめらかな線を、step cm ごとの点にする"""
    P = [Vector(p) for p in points]
    if len(P) < 3:
        L = (P[1] - P[0]).length
        k = max(1, int(L / step))
        return [P[0].lerp(P[1], i / k) for i in range(k + 1)]
    P = [P[0] * 2 - P[1]] + P + [P[-1] * 2 - P[-2]]
    out = []
    for i in range(1, len(P) - 2):
        a, b, c, d = P[i - 1:i + 3]
        k = max(2, int((c - b).length / step))
        for j in range(k):
            t = j / k
            out.append(0.5 * ((2 * b) + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3))
    out.append(P[-2].copy())
    return out


class Kit:
    def __init__(self, name, tex=2048, seed=7):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        sc = bpy.context.scene
        sc.unit_settings.system = "METRIC"
        sc.unit_settings.scale_length = 0.01
        self.name = name
        self.tex = tex
        self.parts = {}          # 部品名 -> {"objs": [...], "pivot": Vector}
        self.cur = None
        self.furs = []           # 焼き付け用の毛 (ゲームには入らない)
        self.want_fur = None
        self.rng = random.Random(seed)
        self.t0 = time.time()

    # ---- 部品の切り替え -----------------------------------------------------
    def part(self, name, pivot=(0, 0, 0)):
        """これ以降に作る形は、この部品に入る。pivot はゲーム側で部品を置く (回す) 中心"""
        self.parts.setdefault(name, {"objs": [], "pivot": Vector(pivot)})
        self.cur = name
        return self

    def _commit(self, bm, mat, smooth=35.0):
        for v in bm.verts:
            v.co.y = -v.co.y
        bmesh.ops.reverse_faces(bm, faces=bm.faces[:])
        me = bpy.data.meshes.new("m")
        bm.to_mesh(me)
        bm.free()
        me.materials.append(_material(mat))
        me.shade_smooth()
        me.set_sharp_from_angle(angle=math.radians(smooth))
        ob = bpy.data.objects.new("o", me)
        bpy.context.scene.collection.objects.link(ob)
        self.parts[self.cur]["objs"].append(ob)
        return ob

    @staticmethod
    def _bevel(bm, width, seg=2, angle=30.0):
        if width <= 0.0:
            return
        bm.normal_update()
        es = [e for e in bm.edges if len(e.link_faces) == 2 and e.calc_face_angle(0.0) > math.radians(angle)]
        if es:
            bmesh.ops.bevel(bm, geom=es, offset=width, segments=seg, profile=0.6, affect="EDGES", clamp_overlap=True)

    # ---- 基本の形 -----------------------------------------------------------
    def box(self, c, s, mat, bevel=0.5, r=None, seg=2):
        """中心 c、大きさ s (x, y, z)。r = rot(...) で回す"""
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * s[0], v.co.y * s[1], v.co.z * s[2]))
        self._bevel(bm, min(bevel, min(s) * 0.45), seg)
        self._place(bm, c, r)
        return self._commit(bm, mat)

    @staticmethod
    def _place(bm, c, r=None):
        m = Matrix.Translation(Vector(c)) @ (r.to_4x4() if r is not None else Matrix())
        bm.transform(m)

    def prism(self, pts, depth, mat, c=(0, 0, 0), d="y", bevel=0.5, up=(0, 0, 1)):
        """面 d の上の 2D の輪郭 pts [(u, v)...] を、厚み depth の板にする (c が厚みの中心)"""
        bm = bmesh.new()
        a = [bm.verts.new((p[0], p[1], -depth / 2)) for p in pts]
        b = [bm.verts.new((p[0], p[1], depth / 2)) for p in pts]
        bm.faces.new(list(reversed(a)))
        bm.faces.new(b)
        k = len(pts)
        for i in range(k):
            bm.faces.new((a[i], a[(i + 1) % k], b[(i + 1) % k], b[i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        self._bevel(bm, bevel, 2, 28.0)
        self._place(bm, c, basis(d, up))
        return self._commit(bm, mat)

    def arch(self, r_in, r_out, depth, mat, c=(0, 0, 0), d="x", a0=0.0, a1=180.0, seg=28, leg=0.0, bevel=0.5, sx=1.0):
        """半円の門。leg > 0 なら両側に足を伸ばす。sx で横に広げる"""
        outer, inner = [], []
        for i in range(seg + 1):
            a = math.radians(a0 + (a1 - a0) * i / seg)
            outer.append((math.cos(a) * r_out * sx, math.sin(a) * r_out))
            inner.append((math.cos(a) * r_in * sx, math.sin(a) * r_in))
        if leg > 0.0:
            outer = [(outer[0][0], outer[0][1] - leg)] + outer + [(outer[-1][0], outer[-1][1] - leg)]
            inner = [(inner[0][0], inner[0][1] - leg)] + inner + [(inner[-1][0], inner[-1][1] - leg)]
        return self.strip_prism(outer, inner, depth, mat, c, d, bevel)

    def strip_prism(self, outer, inner, depth, mat, c=(0, 0, 0), d="y", bevel=0.4, closed=False, up=(0, 0, 1)):
        """外側と内側の線 (同じ点数) にはさまれた帯を板にする。closed なら輪"""
        bm = bmesh.new()
        k = len(outer)
        rows = []
        for z in (-depth / 2, depth / 2):
            rows.append(([bm.verts.new((*p, z)) for p in outer], [bm.verts.new((*p, z)) for p in inner]))
        (o0, i0), (o1, i1) = rows
        rng = range(k) if closed else range(k - 1)
        for i in rng:
            j = (i + 1) % k
            bm.faces.new((o0[i], o0[j], i0[j], i0[i]))
            bm.faces.new((o1[i], i1[i], i1[j], o1[j]))
            bm.faces.new((o0[i], o1[i], o1[j], o0[j]))
            bm.faces.new((i0[i], i0[j], i1[j], i1[i]))
        if not closed:
            for i in (0, k - 1):
                bm.faces.new((o0[i], i0[i], i1[i], o1[i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        self._bevel(bm, bevel, 2, 40.0)
        self._place(bm, c, basis(d, up))
        return self._commit(bm, mat)

    def cyl(self, c, r, h, mat, d="z", r2=None, seg=32, bevel=0.3):
        """中心 c、半径 r (先は r2)、長さ h、向き d"""
        r2 = r if r2 is None else r2
        b = min(bevel, r * 0.45, r2 * 0.45 if r2 > 0 else 1.0, h * 0.45)
        prof = [(0, -h / 2), (r - b, -h / 2), (r - b * 0.3, -h / 2 + b * 0.3), (r, -h / 2 + b)]
        prof += [(r2, h / 2 - b), (r2 - b * 0.3, h / 2 - b * 0.3), (r2 - b, h / 2), (0, h / 2)]
        return self.lathe(c, prof, mat, d, seg)

    def lathe(self, c, prof, mat, d="z", seg=48, smooth=35.0, sy=1.0):
        """断面 prof [(半径, 高さ)...] を、向き d の軸でぐるりと回した形 (半径 0 で閉じる)"""
        bm = bmesh.new()
        rings = []
        for (r, z) in prof:
            if r <= 1e-4:
                rings.append([bm.verts.new((0, 0, z))])
            else:
                rings.append([bm.verts.new((math.cos(2 * math.pi * i / seg) * r, math.sin(2 * math.pi * i / seg) * r * sy, z)) for i in range(seg)])
        for a, b in zip(rings, rings[1:]):
            if len(a) == 1 and len(b) == 1:
                continue
            for i in range(seg):
                j = (i + 1) % seg
                if len(a) == 1:
                    bm.faces.new((a[0], b[i], b[j]))
                elif len(b) == 1:
                    bm.faces.new((a[i], a[j], b[0]))
                else:
                    bm.faces.new((a[i], a[j], b[j], b[i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        self._place(bm, c, basis(d))
        return self._commit(bm, mat, smooth)

    def pipe_shell(self, c, r_out, r_in, h, mat, d="z", seg=40, bevel=0.3):
        """中が空いた筒"""
        b = min(bevel, (r_out - r_in) * 0.4)
        p = [(r_in, -h / 2 + b), (r_in + b, -h / 2), (r_out - b, -h / 2), (r_out, -h / 2 + b), (r_out, h / 2 - b), (r_out - b, h / 2), (r_in + b, h / 2), (r_in, h / 2 - b), (r_in, -h / 2 + b)]
        return self.lathe(c, p, mat, d, seg)

    def ellipsoid(self, c, s, mat, seg=40, rings=24, r=None):
        """半径 s = (x, y, z) の丸"""
        bm = bmesh.new()
        bmesh.ops.create_uvsphere(bm, u_segments=seg, v_segments=rings, radius=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * s[0], v.co.y * s[1], v.co.z * s[2]))
        self._place(bm, c, r)
        return self._commit(bm, mat, 80.0)

    def ring(self, c, R, r, mat, d="z", seg=48, sides=12):
        """輪 (ドーナツ)"""
        prof = [(R + math.cos(2 * math.pi * i / sides) * r, math.sin(2 * math.pi * i / sides) * r) for i in range(sides + 1)]
        return self.lathe(c, prof, mat, d, seg, 80.0)

    def _sweep(self, pts, radii, mat, sides=14, cap=True, smooth=45.0):
        bm = bmesh.new()
        tang = []
        for i in range(len(pts)):
            a, b = pts[max(0, i - 1)], pts[min(len(pts) - 1, i + 1)]
            t = b - a
            tang.append(t.normalized() if t.length > 1e-6 else Vector((0, 0, 1)))
        n = tang[0].orthogonal().normalized()
        rings = []
        for p, t, r in zip(pts, tang, radii):
            n = (n - t * n.dot(t)).normalized()
            b = t.cross(n)
            rings.append([bm.verts.new(p + (n * math.cos(2 * math.pi * i / sides) + b * math.sin(2 * math.pi * i / sides)) * r) for i in range(sides)])
        for a, b in zip(rings, rings[1:]):
            for i in range(sides):
                j = (i + 1) % sides
                bm.faces.new((a[i], a[j], b[j], b[i]))
        if cap:
            bm.faces.new(list(reversed(rings[0])))
            bm.faces.new(rings[-1])
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        return self._commit(bm, mat, smooth)

    def tube(self, points, r, mat, step=1.5, sides=14, straight=False):
        """なめらかに曲がる管。straight=True なら点をそのまま結ぶ"""
        pts = [Vector(p) for p in points] if straight else spline(points, step)
        return self._sweep(pts, [r] * len(pts), mat, sides)

    def hose(self, points, r, mat="rubber", pitch=2.2, depth=0.16, sides=24):
        """じゃばらホース"""
        pts = spline(points, pitch / 6.0)
        acc, radii = 0.0, []
        for i, p in enumerate(pts):
            if i:
                acc += (p - pts[i - 1]).length
            w = 0.5 + 0.5 * math.cos(2 * math.pi * acc / pitch)
            radii.append(r * (1.0 - depth * (1.0 - w ** 0.6)))
        return self._sweep(pts, radii, mat, sides, True, 70.0)

    # ---- 細部 ---------------------------------------------------------------
    def rivet(self, c, d="z", r=0.8, mat="brass"):
        prof = [(r, -0.15 * r), (r, 0.12 * r), (r * 0.86, 0.38 * r), (r * 0.5, 0.58 * r), (0, 0.66 * r)]
        return self.lathe(c, prof, mat, d, 12, 60.0)

    def bolt(self, c, d="z", r=1.0, mat="brass"):
        """六角ボルト (座金付き)"""
        self.lathe(c, [(r * 1.5, -0.1 * r), (r * 1.5, 0.22 * r), (r * 1.35, 0.32 * r), (0, 0.32 * r)], mat, d, 18)
        cc = Vector(c) + _dir(d) * (0.32 * r)
        return self.lathe(cc, [(r, 0), (r, 0.6 * r), (r * 0.84, 0.8 * r), (0, 0.8 * r)], mat, d, 6, 20.0)

    def rivets_line(self, a, b, n, d="z", r=0.8, mat="brass"):
        a, b = Vector(a), Vector(b)
        for i in range(n):
            self.rivet(a.lerp(b, i / max(1, n - 1)), d, r, mat)

    def rivets_ring(self, c, R, n, d="z", r=0.8, mat="brass", face="axis", phase=0.0):
        """輪に並べる。face='axis' は軸の向き、'out' は外向き"""
        B = basis(d)
        for i in range(n):
            a = 2 * math.pi * (i + phase) / n
            o = B @ Vector((math.cos(a), math.sin(a), 0))
            self.rivet(Vector(c) + o * R, d if face == "axis" else o, r, mat)

    def on(self, c, d, u=0.0, v=0.0, w=0.0):
        """面 (中心 c、向き d) の上の点。u = 横、v = 上、w = 手前"""
        return Vector(c) + basis(d) @ Vector((u, v, w))

    def slab(self, c, d, w, h, t, mat, bevel=0.35, r=None):
        """面 d に貼る板。横 w、縦 h、厚み t (c が板の中心)"""
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * w, v.co.y * h, v.co.z * t))
        self._bevel(bm, min(bevel, min(w, h, t) * 0.45))
        self._place(bm, c, basis(d) if r is None else basis(d) @ r)
        return self._commit(bm, mat)

    def frame(self, c, d, w, h, t, depth, mat="brass", bevel=0.3, rivets=0, rr=0.5):
        """四角い枠。外のり w x h、枠の幅 t、厚み depth。rivets = 1 辺の鋲の数"""
        o = [(-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, h / 2), (-w / 2, h / 2)]
        i = [(-w / 2 + t, -h / 2 + t), (w / 2 - t, -h / 2 + t), (w / 2 - t, h / 2 - t), (-w / 2 + t, h / 2 - t)]
        self.strip_prism(o, i, depth, mat, c, d, bevel, True)
        if rivets > 0:
            uu, vv = w / 2 - t / 2, h / 2 - t / 2
            for k in range(rivets):
                f = -1 + 2 * k / max(1, rivets - 1)
                for s in (-1, 1):
                    self.rivet(self.on(c, d, f * uu, s * vv, depth / 2), d, rr, mat)
                    if 0 < k < rivets - 1:
                        self.rivet(self.on(c, d, s * uu, f * vv, depth / 2), d, rr, mat)

    def louvers(self, c, d, w, h, n, mat, back="dark", depth=1.6):
        """鎧戸: 暗い奥板 + 斜めの羽板"""
        self.slab(self.on(c, d, 0, 0, -depth * 0.3), d, w, h, 0.4, back, 0.0)
        p = h / n
        for i in range(n):
            self.slab(self.on(c, d, 0, -h / 2 + p * (i + 0.5), depth * 0.15), d, w, p * 1.05, 0.5, mat, 0.18, rot(rx=-32))

    def grille(self, c, d, w, h, pitch=1.6, wire=0.16, mat="brass", back="dark"):
        """金網: 暗い奥板 + 縦横の針金"""
        self.slab(self.on(c, d, 0, 0, -0.5), d, w, h, 0.4, back, 0.0)
        nu, nv = max(1, int(w / pitch)), max(1, int(h / pitch))
        for i in range(1, nu):
            self.slab(self.on(c, d, -w / 2 + w * i / nu, 0, 0), d, wire * 2, h, wire * 2, mat, 0.0)
        for i in range(1, nv):
            self.slab(self.on(c, d, 0, -h / 2 + h * i / nv, 0.1), d, w, wire * 2, wire * 2, mat, 0.0)

    def diamond(self, c, d, w, h, mat="brass", t=0.5, inlay=None):
        """菱形の飾り (トランプのダイヤ)。inlay で内側の色を変える"""
        self.prism([(0, -h / 2), (w / 2, 0), (0, h / 2), (-w / 2, 0)], t, mat, c, d, 0.15)
        if inlay:
            k = 0.66
            self.prism([(0, -h / 2 * k), (w / 2 * k, 0), (0, h / 2 * k), (-w / 2 * k, 0)], t * 0.5, inlay, self.on(c, d, 0, 0, t * 0.45), d, 0.08)

    def gauge(self, c, d, r, angle=40.0, mat="brass"):
        """丸い計器 (目盛りと針)。angle = 針の向き (0 = 真上、+ = 右)"""
        self.lathe(c, [(r * 1.18, 0), (r * 1.18, 0.9), (r * 1.08, 1.3), (r * 0.98, 1.3), (r * 0.95, 0.7)], mat, d, 36)
        self.lathe(c, [(r * 0.97, 0.55), (0, 0.55)], "dial", d, 36)
        for i in range(11):
            a = math.radians(-130 + 26 * i)
            L = 0.16 if i % 5 else 0.26
            self.slab(self.on(c, d, math.sin(a) * r * (0.9 - L / 2), math.cos(a) * r * (0.9 - L / 2), 0.58), d, r * 0.05, r * L, 0.06, "cardblack", 0.0, rot(rz=-math.degrees(a)))
        a = math.radians(angle)
        self.slab(self.on(c, d, math.sin(a) * r * 0.3, math.cos(a) * r * 0.3, 0.72), d, r * 0.07, r * 0.85, 0.08, "cardred", 0.0, rot(rz=-angle))
        self.cyl(self.on(c, d, 0, 0, 0.75), r * 0.12, 0.3, mat, d, seg=14, bevel=0.05)

    def button(self, c, d, r, mat="redbutton", rim="brass"):
        self.lathe(c, [(r * 1.5, 0), (r * 1.5, 0.35), (r * 1.25, 0.6), (r, 0.6)], rim, d, 24)
        self.lathe(c, [(r, 0.3), (r, 0.95), (r * 0.8, 1.25), (0, 1.35)], mat, d, 24, 60.0)

    def lever(self, c, d, length=4.0, tilt=25.0, mat="steel", knob="black"):
        self.slab(c, d, 1.4, length * 1.1, 0.5, "gunmetal", 0.15)
        B = basis(d) @ rot(rx=-tilt)
        a = Vector(c)
        b = a + B @ Vector((0, 0, length))
        self.tube([a, b], 0.28, mat, straight=True, sides=10)
        self.ellipsoid(b, (0.62, 0.62, 0.62), knob, 14, 10)

    def foot(self, c, r=4.5, h=4.0, mat="brass"):
        """丸い台座足。c は床の点"""
        self.lathe(c, [(0, 0), (r, 0), (r, h * 0.28), (r * 0.9, h * 0.42), (r * 0.62, h * 0.55), (r * 0.55, h), (0, h)], mat, "z", 28)

    def bristles(self, c, w, t, h, n=160, mat="bristle", d="-z", r=None):
        """ブラシの毛。c = 根元の中心、横 w、奥行き t、長さ h (向き d に伸びる)"""
        bm = bmesh.new()
        for _ in range(n):
            u, v = self.rng.uniform(-w / 2, w / 2), self.rng.uniform(-t / 2, t / 2)
            L = h * self.rng.uniform(0.86, 1.0)
            lx, ly = self.rng.uniform(-0.08, 0.08) * h, self.rng.uniform(-0.08, 0.08) * h
            k = 0.16
            a = [bm.verts.new((u + math.cos(q) * k, v + math.sin(q) * k, 0)) for q in (0.0, 2.094, 4.189)]
            tip = [bm.verts.new((u + lx + math.cos(q) * k * 0.6, v + ly + math.sin(q) * k * 0.6, L)) for q in (0.0, 2.094, 4.189)]
            for i in range(3):
                j = (i + 1) % 3
                bm.faces.new((a[i], a[j], tip[j], tip[i]))
            bm.faces.new(tip)
        self._place(bm, c, basis(d) if r is None else r)
        return self._commit(bm, mat)

    def card(self, c, r=None, s=1.0, back="cardred"):
        """裏向きのトランプ 1 枚 (8.8 x 6.3 cm)。白い縁 + 裏の色 + まん中の小さな丸。表は、ゲームの中の本物のカードだけが見せる"""
        m = r if r is not None else Matrix.Identity(3)
        self.box(c, (8.8 * s, 6.3 * s, 0.10), "card", 0.0, m)
        self.box(Vector(c) + m @ Vector((0, 0, 0.03)), (7.9 * s, 5.4 * s, 0.10), back, 0.0, m)
        self.lathe(Vector(c) + m @ Vector((0, 0, 0.09)), [(0.85 * s, 0), (0.85 * s, 0.01), (0.62 * s, 0.01), (0.62 * s, 0)], "card", tuple(m @ Vector((0, 0, 1))), 18)

    # ========================================================================
    # 仕上げ
    # ========================================================================
    def finish(self, views=None, target=(0, 0, 45), dist=230.0, fov=32.0):
        """見本の絵を撮り、bake のときはテクスチャと FBX も書き出す"""
        mode = _mode()
        tris = self._join_parts()
        print("[kit] %s: %s" % (self.name, ", ".join("%s=%d" % kv for kv in tris.items())), "total", sum(tris.values()))
        if self.want_fur is not None:
            self.fur(**self.want_fur)
        self._render(views or [(35, 18), (-40, 22), (145, 25), (90, 8)], Vector(target), dist, fov)
        for f in self.furs:
            f.hide_render = True
        if mode == "bake":
            self._bake()
            self._export()
        print("[kit] done %s in %.0fs" % (self.name, time.time() - self.t0))

    def _join_parts(self):
        tris = {}
        for name, p in self.parts.items():
            objs = p["objs"]
            bpy.ops.object.select_all(action="DESELECT")
            for o in objs:
                o.select_set(True)
            bpy.context.view_layer.objects.active = objs[0]
            if len(objs) > 1:
                bpy.ops.object.join()
            o = bpy.context.view_layer.objects.active
            o.name = o.data.name = "SM_%s_%s" % (self.name, name)
            bm = bmesh.new()
            bm.from_mesh(o.data)
            bmesh.ops.triangulate(bm, faces=bm.faces[:])
            bm.to_mesh(o.data)
            bm.free()
            p["obj"] = o
            tris[name] = len(o.data.polygons)
        return tris

    @staticmethod
    def _gpu():
        sc = bpy.context.scene
        sc.render.engine = "CYCLES"
        try:
            pr = bpy.context.preferences.addons["cycles"].preferences
            pr.compute_device_type = "OPTIX"
            pr.get_devices()
            for dv in pr.devices:
                dv.use = dv.type == "OPTIX"
            sc.cycles.device = "GPU"
        except Exception as e:  # noqa: BLE001
            print("[kit] GPU not available:", e)

    def _render(self, views, target, dist, fov):
        self._gpu()
        sc = bpy.context.scene
        sc.cycles.samples = 48
        sc.cycles.use_denoising = True
        sc.render.resolution_x, sc.render.resolution_y = 800, 640
        sc.view_settings.view_transform = "AgX"
        sc.view_settings.look = "AgX - Medium High Contrast"
        w = bpy.data.worlds.new("w")
        sc.world = w
        try:
            w.use_nodes = True
        except Exception:  # noqa: BLE001
            pass
        nt = w.node_tree
        bg = nt.nodes.get("Background") or nt.nodes.new("ShaderNodeBackground")
        wo = nt.nodes.get("World Output") or nt.nodes.new("ShaderNodeOutputWorld")
        nt.links.new(bg.outputs[0], wo.inputs[0])
        bg.inputs[0].default_value = (0.16, 0.16, 0.18, 1.0)
        bg.inputs[1].default_value = 0.8
        tmp = []
        bpy.ops.mesh.primitive_plane_add(size=3000, location=(0, 0, self._floor() - 0.02))
        floor = bpy.context.active_object
        fm = bpy.data.materials.new("floor")
        try:
            fm.use_nodes = True
        except Exception:  # noqa: BLE001
            pass
        fm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.05, 0.05, 0.055, 1)
        fm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.7
        floor.data.materials.append(fm)
        tmp.append(floor)
        cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
        cam.data.angle = math.radians(fov)
        cam.data.clip_end = 100000
        cam.data.clip_start = 0.1
        sc.collection.objects.link(cam)
        sc.camera = cam
        tmp.append(cam)
        lights = []
        for (size, power) in ((0.9, 2.4), (0.7, 1.5), (1.3, 0.7)):
            ld = bpy.data.lights.new("l", "AREA")
            ld.size = size * dist * 0.5
            ld.energy = power * dist * dist * 3.2
            lo = bpy.data.objects.new("l", ld)
            sc.collection.objects.link(lo)
            lights.append(lo)
            tmp.append(lo)
        lights[1].data.color = (0.75, 0.86, 1.0)
        tv = Vector((target.x, -target.y, target.z))

        def orbit(yaw, pitch, d):
            a, b = math.radians(yaw), math.radians(pitch)
            return tv + Vector((math.cos(a) * math.cos(b), -math.sin(a) * math.cos(b), math.sin(b))) * d

        def aim(ob):
            ob.rotation_euler = (tv - ob.location).to_track_quat("-Z", "Y").to_euler()

        out = os.path.join(PREVIEW_ROOT, self.name)
        os.makedirs(out, exist_ok=True)
        files = []
        for i, (yaw, pitch) in enumerate(views):
            cam.location = orbit(yaw, pitch, dist)
            aim(cam)
            for lo, (dy, dp, k) in zip(lights, ((45, 48, 1.1), (-150, 40, 1.2), (-50, 15, 1.3))):
                lo.location = orbit(yaw + dy, dp, dist * k)
                aim(lo)
            f = os.path.join(out, "view%d.png" % i)
            sc.render.filepath = f
            bpy.ops.render.render(write_still=True)
            files.append(f)
        self._sheet(files, os.path.join(out, "sheet.png"))
        for o in tmp:
            bpy.data.objects.remove(o)
        print("[kit] preview:", os.path.join(out, "sheet.png"))

    def _floor(self):
        return min((p["obj"].matrix_world @ Vector(c)).z for p in self.parts.values() for c in p["obj"].bound_box)

    @staticmethod
    def _load(f):
        im = bpy.data.images.load(f)
        a = np.empty(im.size[0] * im.size[1] * 4, dtype=np.float32)
        im.pixels.foreach_get(a)
        a = a.reshape(im.size[1], im.size[0], 4)
        bpy.data.images.remove(im)
        return a

    def _sheet(self, files, path):
        ims = [self._load(f) for f in files]
        if len(ims) % 2:
            ims.append(np.zeros_like(ims[0]))
        rows = [np.concatenate(ims[i:i + 2], axis=1) for i in range(0, len(ims), 2)]
        a = np.concatenate(list(reversed(rows)), axis=0)
        im = bpy.data.images.new("sheet", a.shape[1], a.shape[0])
        im.pixels.foreach_set(a.astype(np.float32).ravel())
        im.filepath_raw = path
        im.file_format = "PNG"
        im.save()
        bpy.data.images.remove(im)

    # ---- 短い毛 (焼き付け用) --------------------------------------------------
    def fur(self, per_cm2=230, length=0.34, lay=1.5):
        """起毛の布の面すべてに短い毛を生やす。見本の絵には写り、bake では表面の絵として焼き付ける。ゲームには入らない"""
        rng = random.Random(5)
        self.furs = []
        for name, (root, tip) in FUZZ.items():
            verts, faces, norms, uvs = [], [], [], []
            for p in self.parts.values():
                me = p["obj"].data
                idx = [i for i, m in enumerate(me.materials) if m and m.name == "K_" + name]
                co, vn = [v.co for v in me.vertices], [v.normal for v in me.vertices]
                for f in me.polygons:
                    if f.material_index not in idx:
                        continue
                    (ia, ib, ic) = f.vertices
                    a, b, c, na, nb, nc = co[ia], co[ib], co[ic], vn[ia], vn[ib], vn[ic]
                    cnt = f.area * per_cm2
                    for _ in range(int(cnt) + (rng.random() < cnt - int(cnt))):
                        u, v = rng.random(), rng.random()
                        if u + v > 1:
                            u, v = 1 - u, 1 - v
                        q = a + (b - a) * u + (c - a) * v
                        nn = (na * (1 - u - v) + nb * u + nc * v).normalized()
                        flow = mnoise.noise_vector(q * 0.45) * 0.9 + Vector((0, 0, -0.75))      # 下向き + ゆるいうず
                        t = flow - nn * flow.dot(nn)
                        d = (nn + t * lay + Vector((rng.gauss(0, .30), rng.gauss(0, .30), rng.gauss(0, .30)))).normalized()
                        L = length * rng.uniform(0.6, 1.15)
                        side = d.cross(nn + Vector((rng.gauss(0, .3), rng.gauss(0, .3), rng.gauss(0, .3)))).normalized() * rng.uniform(0.020, 0.034)
                        k = len(verts)
                        m = q + d * L * 0.55 + nn * 0.02
                        verts += [q - side, q + side, m + side * 0.8, m - side * 0.8, q + d * L - nn * 0.03]
                        faces += [(k, k + 1, k + 2, k + 3), (k + 3, k + 2, k + 4)]
                        norms += [(nn * 1.6 + d * 0.6 + side * 6).normalized()] * 5
                        cu = rng.uniform(0.01, 0.99)
                        uvs += [cu, 0.02, cu, 0.02, cu, 0.55, cu, 0.55, cu, 0.55, cu, 0.55, cu, 0.98]
            if not verts:
                continue
            me = bpy.data.meshes.new("fur")
            me.from_pydata(verts, [], faces)
            me.uv_layers.new(name="UVMap").data.foreach_set("uv", uvs)
            me.shade_smooth()
            me.normals_split_custom_set_from_vertices(norms)
            me.materials.append(self._fur_material(name, root, tip))
            ob = bpy.data.objects.new("fur_" + name, me)
            bpy.context.scene.collection.objects.link(ob)
            self.furs.append(ob)
            print("[kit] fur", name, len(verts) // 5)

    @staticmethod
    def _fur_material(name, root, tip):
        S = 128
        rg = np.random.default_rng(3)
        px = np.ones((S, S, 4), dtype=np.float32)
        v = np.linspace(0, 1, S)[:, None]
        tone = rg.uniform(0.80, 1.18, S)[None, :]
        for ch in range(3):
            px[..., ch] = (root[ch] + (tip[ch] - root[ch]) * v ** 1.1) * tone
        im = bpy.data.images.new("ramp_" + name, S, S, float_buffer=True, is_data=True)
        im.pixels.foreach_set(px.ravel())
        im.pack()
        m = bpy.data.materials.new("F_" + name)
        try:
            m.use_nodes = True
        except Exception:  # noqa: BLE001
            pass
        n = _Nodes(m)
        t = n.add("ShaderNodeTexImage")
        t.image = im
        b = n.add("ShaderNodeBsdfPrincipled")
        n.put(b.inputs["Base Color"], t.outputs[0])
        b.inputs["Roughness"].default_value = 0.95
        e = n.add("ShaderNodeEmission")
        n.put(e.inputs["Color"], t.outputs[0])
        o = n.add("ShaderNodeOutputMaterial")
        n.t.links.new(b.outputs[0], o.inputs["Surface"])
        _SHADERS[m.name] = {"shade": b, "bc": e, "orm": b, "glow": b, "out": o.inputs["Surface"], "img": n.add("ShaderNodeTexImage")}
        return m

    def _bake_fur(self, j, key, img):
        """j (展開図つきの全体) の、起毛の面だけに、毛の見た目を焼き重ねる"""
        fuzz = {"K_" + x for x in FUZZ}

        def only_fuzz(src, nm):
            o = src.copy()
            o.data = src.data.copy()
            o.name = nm
            bpy.context.scene.collection.objects.link(o)
            keep = {i for i, m in enumerate(o.data.materials) if m and m.name in fuzz}
            bm = bmesh.new()
            bm.from_mesh(o.data)
            bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index not in keep], context="FACES")
            bm.to_mesh(o.data)
            bm.free()
            return o
        base, target = only_fuzz(j, "fur_base"), only_fuzz(j, "fur_target")
        j.hide_render = True
        for f in self.furs:
            f.hide_render = False
        bpy.ops.object.select_all(action="DESELECT")
        for o in self.furs + [base, target]:
            o.select_set(True)
        bpy.context.view_layer.objects.active = target
        bk = bpy.context.scene.render.bake
        bk.use_clear, bk.use_selected_to_active, bk.cage_extrusion, bk.max_ray_distance = False, True, 0.42, 0.50
        if key == "n":
            bpy.ops.object.bake(type="NORMAL", normal_space="TANGENT", normal_r="POS_X", normal_g="NEG_Y", normal_b="POS_Z")
        else:
            bpy.ops.object.bake(type="EMIT")
        bk.use_clear, bk.use_selected_to_active = True, False
        for f in self.furs:
            f.hide_render = True
        j.hide_render = False
        bpy.data.objects.remove(base)
        bpy.data.objects.remove(target)
        bpy.ops.object.select_all(action="DESELECT")
        j.select_set(True)
        bpy.context.view_layer.objects.active = j

    def _bake(self):
        # 全部品を 1 つにまとめた写しに展開図を作って焼き、展開図を元の部品へ戻す
        objs = [p["obj"] for p in self.parts.values()]
        counts = [len(o.data.loops) for o in objs]
        bpy.ops.object.select_all(action="DESELECT")
        dup = []
        for o in objs:
            c = o.copy()
            c.data = o.data.copy()
            bpy.context.scene.collection.objects.link(c)
            dup.append(c)
            o.hide_render = True
            c.select_set(True)
        bpy.context.view_layer.objects.active = dup[0]
        if len(dup) > 1:
            bpy.ops.object.join()
        j = bpy.context.view_layer.objects.active
        t = time.time()
        j.data.uv_layers.new(name="UVMap")
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(62), island_margin=0.0, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
        bpy.ops.uv.select_all(action="SELECT")
        bpy.ops.uv.average_islands_scale()
        bpy.ops.uv.pack_islands(rotate=True, rotate_method="CARDINAL", margin_method="FRACTION", margin=3.0 / self.tex, shape_method="AABB")
        bpy.ops.object.mode_set(mode="OBJECT")
        print("[kit] uv %.0fs" % (time.time() - t))

        sc = bpy.context.scene
        sc.cycles.use_denoising = False
        sc.render.bake.margin = 6
        sc.render.bake.margin_type = "EXTEND"
        sc.render.bake.use_clear = True
        out = os.path.join(OUT_ROOT, self.name)
        os.makedirs(out, exist_ok=True)
        res = {}
        for key, samples in (("bc", 48), ("orm", 48), ("glow", 1), ("n", 24)):
            t = time.time()
            img = bpy.data.images.new("bake_" + key, self.tex, self.tex, alpha=False, float_buffer=True, is_data=True)
            for m in _SHADERS.values():
                m["img"].image = img
            for mname, s in _SHADERS.items():
                nt = bpy.data.materials[mname].node_tree
                nt.nodes.active = s["img"]
            sc.cycles.samples = samples
            if key == "n":
                _use("shade")
                bpy.ops.object.bake(type="NORMAL", normal_space="TANGENT", normal_r="POS_X", normal_g="NEG_Y", normal_b="POS_Z")
            else:
                _use(key)
                bpy.ops.object.bake(type="EMIT")
            if self.furs and key in ("bc", "n"):
                self._bake_fur(j, key, img)
            a = np.empty(self.tex * self.tex * 4, dtype=np.float32)
            img.pixels.foreach_get(a)
            res[key] = np.clip(a.reshape(self.tex, self.tex, 4), 0.0, 1.0)
            print("[kit] bake %s %.0fs" % (key, time.time() - t))
        _use("shade")

        bc = res["bc"].copy()
        lin = bc[..., :3]
        bc[..., :3] = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * np.power(np.maximum(lin, 1e-8), 1 / 2.4) - 0.055)
        bc[..., 3] = 1.0
        orm = res["orm"].copy()
        orm[..., 3] = res["glow"][..., 0]
        nrm = res["n"].copy()
        nrm[..., 3] = 1.0
        for suffix, a in (("BC", bc), ("N", nrm), ("ORM", orm)):
            im = bpy.data.images.new("out", self.tex, self.tex, alpha=True, is_data=True)
            im.alpha_mode = "CHANNEL_PACKED"
            im.pixels.foreach_set(a.astype(np.float32).ravel())
            im.filepath_raw = os.path.join(out, "T_%s_%s.png" % (self.name, suffix))
            im.file_format = "PNG"
            im.save()

        uv = np.empty(len(j.data.loops) * 2, dtype=np.float32)
        j.data.uv_layers.active.data.foreach_get("uv", uv)
        k = 0
        for o, c in zip(objs, counts):
            o.data.uv_layers.new(name="UVMap")
            o.data.uv_layers.active.data.foreach_set("uv", uv[k * 2:(k + c) * 2])
            k += c
            o.hide_render = False
        bpy.data.objects.remove(j)

    def _export(self):
        out = os.path.join(OUT_ROOT, self.name)
        one = bpy.data.materials.new("M_" + self.name)
        info = {}
        for name, p in self.parts.items():
            o = p["obj"]
            pv = Vector((p["pivot"].x, -p["pivot"].y, p["pivot"].z))
            o.data.transform(Matrix.Translation(-pv))
            o.data.materials.clear()
            o.data.materials.append(one)
            o.data.polygons.foreach_set("material_index", [0] * len(o.data.polygons))
            o.data.update()
            co = np.empty(len(o.data.vertices) * 3, dtype=np.float32)
            o.data.vertices.foreach_get("co", co)
            co = co.reshape(-1, 3) * np.array([1, -1, 1])
            info[name] = {"pivot": [round(x, 3) for x in p["pivot"]], "min": [round(float(x), 2) for x in co.min(0)], "max": [round(float(x), 2) for x in co.max(0)], "tris": len(o.data.polygons)}
            bpy.ops.object.select_all(action="DESELECT")
            o.select_set(True)
            bpy.context.view_layer.objects.active = o
            bpy.ops.export_scene.fbx(filepath=os.path.join(out, o.name + ".fbx"), use_selection=True, object_types={"MESH"},
                                     global_scale=1.0, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE",
                                     mesh_smooth_type="OFF", use_tspace=False, bake_anim=False, add_leaf_bones=False)
        with open(os.path.join(out, "parts.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(info, f, indent=1, ensure_ascii=False)
        print("[kit] exported", json.dumps(info))
