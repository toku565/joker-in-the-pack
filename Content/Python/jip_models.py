"""
Joker in the Pack - Blender で作った装置モデルの取り込み。

元データ: RawAssets/Models/<名前>/ (Tools/models/<名前>.py で作る)
できる物: /Game/JokerInThePack/Models/<名前>/  SM_... T_... MI_<名前>
          /Game/JokerInThePack/Materials/M_Prop (共通の材質), M_Plush (ぬいぐるみの布)

使い方 (エディタを閉じて):
    UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="import jip_models; jip_models.run('Collector Bat')"
    引数なしなら全部
"""
import json
import os

import unreal

import jip_setup
from jip_setup import AT, EAL, MEL, ROOT, _exists

MODELS = ROOT + "/Models"
# カメラのすぐ前に出る物は、Nanite を使わない (影も落とさない)
NO_NANITE = {"Bat", "BatWings", "Hand", "Blower", "Vacuum"}
# ゲーム側で光る色や透明の材質に替える部品も、Nanite を使わない
NO_NANITE_PARTS = {"Dome", "Ring", "Glass", "Cover"}


def _log(m):
    unreal.log("[JIP models] " + m)


def _raw():
    return os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "RawAssets", "Models")


def _tex_param(mat, name, default, sampler, x, y):
    t = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    t.set_editor_property("parameter_name", name)
    t.set_editor_property("texture", default)
    t.set_editor_property("sampler_type", sampler)
    return t


def _relink():
    """材質を作り直すと、ほかの機種の MI_* の親が外れるので、全部つなぎ直す"""
    for name in sorted(os.listdir(_raw())):
        path = "%s/%s/MI_%s" % (MODELS, name, name)
        if not _exists(path):
            continue
        mi = unreal.load_asset(path)
        MEL.set_material_instance_parent(mi, unreal.load_asset(ROOT + "/Materials/" + _parent_of(name)))
        MEL.update_material_instance(mi)
        EAL.save_loaded_asset(mi)


def _parent_of(name):
    return "M_Plush" if name.startswith("Bat") else "M_Prop"


def make_prop_material(bc, n, orm, force):
    """色・凹凸・ORM (R=影 G=ざらつき B=金属 A=光る所) の 3 枚で描く共通の材質"""
    mat = jip_setup.new_material("M_Prop", force)
    if mat is None:
        return
    P, S = unreal.MaterialProperty, unreal.MaterialSamplerType
    c = _tex_param(mat, "BC", bc, S.SAMPLERTYPE_COLOR, -900, -300)
    nn = _tex_param(mat, "N", n, S.SAMPLERTYPE_NORMAL, -900, 0)
    o = _tex_param(mat, "ORM", orm, S.SAMPLERTYPE_LINEAR_COLOR, -900, 300)
    glow = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 600)
    glow.set_editor_property("parameter_name", "Glow")
    glow.set_editor_property("default_value", 6.0)
    m1 = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -500, 400)
    MEL.connect_material_expressions(o, "A", m1, "A")
    MEL.connect_material_expressions(glow, "", m1, "B")
    m2 = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 400)
    MEL.connect_material_expressions(c, "RGB", m2, "A")
    MEL.connect_material_expressions(m1, "", m2, "B")
    MEL.connect_material_property(c, "RGB", P.MP_BASE_COLOR)
    MEL.connect_material_property(nn, "RGB", P.MP_NORMAL)
    MEL.connect_material_property(o, "R", P.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(o, "G", P.MP_ROUGHNESS)
    MEL.connect_material_property(o, "B", P.MP_METALLIC)
    MEL.connect_material_property(m2, "", P.MP_EMISSIVE_COLOR)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)
    jip_setup.finish(mat)


def make_plush_material(bc, n, orm, force):
    """ぬいぐるみの布: つやが無く、輪郭の近くほど起毛で明るい"""
    mat = jip_setup.new_material("M_Plush", force)
    if mat is None:
        return
    P, S = unreal.MaterialProperty, unreal.MaterialSamplerType
    c = _tex_param(mat, "BC", bc, S.SAMPLERTYPE_COLOR, -900, -300)
    nn = _tex_param(mat, "N", n, S.SAMPLERTYPE_NORMAL, -900, 0)
    o = _tex_param(mat, "ORM", orm, S.SAMPLERTYPE_LINEAR_COLOR, -900, 300)
    fr = MEL.create_material_expression(mat, unreal.MaterialExpressionFresnel, -900, 600)
    fr.set_editor_property("exponent", 2.5)
    fr.set_editor_property("base_reflect_fraction", 0.0)
    up = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 600)
    up.set_editor_property("const_b", 2.2)
    MEL.connect_material_expressions(fr, "", up, "A")
    one = MEL.create_material_expression(mat, unreal.MaterialExpressionAdd, -450, 600)
    one.set_editor_property("const_b", 1.0)
    MEL.connect_material_expressions(up, "", one, "A")
    col = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -200)
    MEL.connect_material_expressions(c, "RGB", col, "A")
    MEL.connect_material_expressions(one, "", col, "B")
    spec = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 200)
    spec.set_editor_property("r", 0.15)
    # 目: ORM の A の所だけ、Glow の強さで琥珀色に光る (ふだんは 0)
    gcol = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -900, 800)
    gcol.set_editor_property("constant", unreal.LinearColor(1.0, 0.40, 0.05, 1.0))
    glow = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 950)
    glow.set_editor_property("parameter_name", "Glow")
    glow.set_editor_property("default_value", 0.0)
    g1 = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 850)
    MEL.connect_material_expressions(o, "A", g1, "A")
    MEL.connect_material_expressions(glow, "", g1, "B")
    g2 = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 850)
    MEL.connect_material_expressions(gcol, "", g2, "A")
    MEL.connect_material_expressions(g1, "", g2, "B")
    MEL.connect_material_property(g2, "", P.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(col, "", P.MP_BASE_COLOR)
    MEL.connect_material_property(nn, "RGB", P.MP_NORMAL)
    MEL.connect_material_property(o, "R", P.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(o, "G", P.MP_ROUGHNESS)
    MEL.connect_material_property(spec, "", P.MP_SPECULAR)
    jip_setup.finish(mat)


def _import(files, dest):
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", f)
        t.set_editor_property("destination_path", dest)
        t.set_editor_property("destination_name", os.path.splitext(os.path.basename(f))[0])
        t.set_editor_property("automated", True)
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("save", False)
        if f.endswith(".fbx"):
            ui = unreal.FbxImportUI()
            ui.set_editor_property("import_mesh", True)
            ui.set_editor_property("import_as_skeletal", False)
            ui.set_editor_property("import_animations", False)
            ui.set_editor_property("import_materials", False)
            ui.set_editor_property("import_textures", False)
            ui.set_editor_property("automated_import_should_detect_type", False)
            ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
            d = ui.static_mesh_import_data
            d.set_editor_property("auto_generate_collision", False)
            d.set_editor_property("generate_lightmap_u_vs", False)
            d.set_editor_property("combine_meshes", True)
            d.set_editor_property("remove_degenerates", False)
            d.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
            t.set_editor_property("options", ui)
        tasks.append(t)
    AT.import_asset_tasks(tasks)


def import_model(name, force_mat=False):
    src = os.path.join(_raw(), name)
    dest = MODELS + "/" + name
    _import([os.path.join(src, f) for f in sorted(os.listdir(src)) if f.endswith((".png", ".fbx"))], dest)
    TC = unreal.TextureCompressionSettings
    tex = {}
    for f in sorted(os.listdir(src)):
        if not f.endswith(".png"):
            continue
        key = os.path.splitext(f)[0]
        t = unreal.load_asset(dest + "/" + key)
        if t is None:
            raise RuntimeError("texture import failed: %s/%s" % (dest, key))
        kind = key.rsplit("_", 1)[1]
        t.set_editor_property("srgb", kind == "BC")
        t.set_editor_property("compression_settings", TC.TC_NORMALMAP if kind == "N" else TC.TC_BC7)
        t.set_editor_property("flip_green_channel", False)
        EAL.save_loaded_asset(t)
        tex[key] = t
    bc, n, orm = (tex["T_%s_%s" % (name, s)] for s in ("BC", "N", "ORM"))
    (make_plush_material if name.startswith("Bat") else make_prop_material)(bc, n, orm, force_mat)

    def instance(iname, parent, params):
        path = dest + "/" + iname
        mi = unreal.load_asset(path) if _exists(path) else AT.create_asset(iname, dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(mi, unreal.load_asset(ROOT + "/Materials/" + parent))
        for p, t in params.items():
            MEL.set_material_instance_texture_parameter_value(mi, p, t)
        MEL.update_material_instance(mi)
        EAL.save_loaded_asset(mi)
        return mi

    main = instance("MI_" + name, _parent_of(name), {"BC": bc, "N": n, "ORM": orm})

    with open(os.path.join(src, "parts.json"), encoding="utf-8") as f:
        info = json.load(f)
    bad = 0
    for part, d in info.items():
        sm = unreal.load_asset("%s/SM_%s_%s" % (dest, name, part))
        if sm is None:
            unreal.log_error("[JIP models] missing mesh %s/%s" % (name, part))
            bad += 1
            continue
        sm.set_material(0, main)
        ns = sm.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", name not in NO_NANITE and part not in NO_NANITE_PARTS)
        sm.set_editor_property("nanite_settings", ns)   # 作り直しもここで走る
        b = sm.get_bounding_box()
        lo, hi = (b.min.x, b.min.y, b.min.z), (b.max.x, b.max.y, b.max.z)
        err = max(max(abs(a - c) for a, c in zip(lo, d["min"])), max(abs(a - c) for a, c in zip(hi, d["max"])))
        if err > 0.1 or sm.get_num_sections(0) != 1:
            unreal.log_error("[JIP models] %s/%s: size mismatch %s %s (expected %s %s) sections %d" % (name, part, lo, hi, d["min"], d["max"], sm.get_num_sections(0)))
            bad += 1
        EAL.save_loaded_asset(sm)
    _log("%s: %d parts, %d problems" % (name, len(info), bad))
    return bad


def run(names="", force_mat=False):
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    todo = names.split() or sorted(d for d in os.listdir(_raw()) if os.path.exists(os.path.join(_raw(), d, "parts.json")))
    jip_setup.fix_solid_usage()   # 光る輪や建設の見本は M_Solid / M_Glass を使う
    bad = sum(import_model(n, force_mat and i == 0) for i, n in enumerate(todo))
    if force_mat:
        _relink()
    _log("DONE %s, problems %d" % (" ".join(todo), bad))
