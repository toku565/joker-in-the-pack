"""
Joker in the Pack - ブロアーの風の素材の取り込みと材質 (元: Tools/models/fx.py → RawAssets/Models/Fx)。

    UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="import jip_fx; jip_fx.run()"

M_FxDust  ほこりと紙くず。インスタンスごとの値: 0 = 濃さ、1 = 絵の番号 (0〜3。4 = 無地の紙くず)、2 = 明るさ
M_FxWind  筒から広がる空気のすじ。Strength (0〜1)
"""
import os

import unreal

import jip_models
import jip_setup
from jip_setup import AT, EAL, MEL, ROOT

DEST = jip_models.MODELS + "/Fx"
P, S = unreal.MaterialProperty, unreal.MaterialSamplerType


def _node(mat, cls, x, y, **props):
    n = MEL.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def _link(src, pin, dst, name):
    if not MEL.connect_material_expressions(src, pin, dst, name):
        raise RuntimeError("link failed: %s.%s -> %s.%s %s" % (src.get_name(), pin, dst.get_name(), name, MEL.get_material_expression_input_names(dst)))


def _out(src, pin, prop):
    if not MEL.connect_material_property(src, pin, prop):
        raise RuntimeError("output failed: %s.%s -> %s" % (src.get_name(), pin, prop))


def _fresh(name):
    path = ROOT + "/Materials/" + name
    if jip_setup._exists(path):
        EAL.delete_asset(path)
    m = AT.create_asset(name, ROOT + "/Materials", unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    return m


def _custom(mat, code, out, names, x, y):
    return jip_setup.custom_node(mat, code, out, names, x, y)


def make_dust(tex):
    mat = _fresh("M_FxDust")
    mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    uv = _node(mat, unreal.MaterialExpressionTextureCoordinate, -1300, 0)
    alpha = _node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1300, 200, data_index=0, const_default_value=1.0)
    kind = _node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1300, 320, data_index=1, const_default_value=0.0)
    tone = _node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1300, 440, data_index=2, const_default_value=1.0)
    cell = _custom(mat, "float k = min(Kind, 3.0); return (saturate(UV) * 0.98 + 0.01 + float2(fmod(k, 2.0), floor(k * 0.5 + 0.01))) * 0.5;", unreal.CustomMaterialOutputType.CMOT_FLOAT2, ["UV", "Kind"], -1000, 0)
    _link(uv, "", cell, "UV")
    _link(kind, "", cell, "Kind")
    t = jip_models._tex_param(mat, "Puff", tex, S.SAMPLERTYPE_LINEAR_COLOR, -750, 0)
    _link(cell, "", t, "UVs")
    col = _custom(mat, "return lerp(float3(0.80, 0.72, 0.60) * Shade, float3(0.86, 0.83, 0.76), step(3.5, Kind)) * Tone;", unreal.CustomMaterialOutputType.CMOT_FLOAT3, ["Shade", "Kind", "Tone"], -400, -100)
    _link(t, "R", col, "Shade")
    _link(kind, "", col, "Kind")
    _link(tone, "", col, "Tone")
    depth = _node(mat, unreal.MaterialExpressionPixelDepth, -1000, 560)
    # 紙くずは四角の端を少しぼかすだけ。カメラのすぐ前に来たほこりは薄くする
    op = _custom(mat, "float2 e = abs(UV - 0.5) * 2.0; float bit = (1.0 - smoothstep(0.6, 1.0, e.x)) * (1.0 - smoothstep(0.6, 1.0, e.y)); return saturate(lerp(A, bit, step(3.5, Kind)) * Alpha * lerp(saturate((Depth - 45.0) / 90.0), 1.0, step(3.5, Kind)));",
                 unreal.CustomMaterialOutputType.CMOT_FLOAT1, ["A", "UV", "Kind", "Alpha", "Depth"], -400, 200)
    for src, pin, name in ((t, "A", "A"), (uv, "", "UV"), (kind, "", "Kind"), (alpha, "", "Alpha"), (depth, "", "Depth")):
        _link(src, pin, op, name)
    fade = _node(mat, unreal.MaterialExpressionDepthFade, -100, 200, fade_distance_default=14.0)
    _link(op, "", fade, "Opacity")
    rough = _node(mat, unreal.MaterialExpressionConstant, -100, 50, r=1.0)
    spec = _node(mat, unreal.MaterialExpressionConstant, -100, 110, r=0.0)
    # 部屋の明かりだけだとカードと同じ明るさになって見えないので、少しだけ自分で明るくする
    lift = _node(mat, unreal.MaterialExpressionScalarParameter, -400, -250, parameter_name="Lift", default_value=5.4)
    em = _node(mat, unreal.MaterialExpressionMultiply, -150, -200)
    warm = _node(mat, unreal.MaterialExpressionConstant3Vector, -400, -350, constant=unreal.LinearColor(1.0, 0.76, 0.52, 1.0))   # 部屋の電球の色に合わせる
    tint = _node(mat, unreal.MaterialExpressionMultiply, -250, -300)
    _link(warm, "", tint, "A")
    _link(lift, "", tint, "B")
    _link(col, "", em, "A")
    _link(tint, "", em, "B")
    _out(em, "", P.MP_EMISSIVE_COLOR)
    _out(col, "", P.MP_BASE_COLOR)
    _out(rough, "", P.MP_ROUGHNESS)
    _out(spec, "", P.MP_SPECULAR)
    _out(fade, "", P.MP_OPACITY)
    jip_setup.finish(mat)


def make_wind(tex):
    mat = _fresh("M_FxWind")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    uv = _node(mat, unreal.MaterialExpressionTextureCoordinate, -1300, 0)
    time = _node(mat, unreal.MaterialExpressionTime, -1300, 150)
    strength = _node(mat, unreal.MaterialExpressionScalarParameter, -1300, 300, parameter_name="Strength", default_value=0.0)
    spin = _node(mat, unreal.MaterialExpressionScalarParameter, -1300, 400, parameter_name="Spin", default_value=1.0)
    a = _custom(mat, "float v = 1.0 - UV.y; return float2(UV.x * 2.0 + v * 0.16 * Spin + T * 0.05 * Spin, v * 0.50 - T * 2.3);   // FBX の取り込みで V が裏返るので戻す (v = 0 が筒の先)", unreal.CustomMaterialOutputType.CMOT_FLOAT2, ["UV", "T", "Spin"], -1000, 0)
    b = _custom(mat, "float v = 1.0 - UV.y; return float2(UV.x * 3.0 - v * 0.12 * Spin + 0.37, v * 0.42 - T * 3.1);", unreal.CustomMaterialOutputType.CMOT_FLOAT2, ["UV", "T", "Spin"], -1000, 200)
    for n in (a, b):
        for src, name in ((uv, "UV"), (time, "T"), (spin, "Spin")):
            _link(src, "", n, name)
    ta = jip_models._tex_param(mat, "WindA", tex, S.SAMPLERTYPE_LINEAR_COLOR, -750, 0)
    tb = jip_models._tex_param(mat, "WindB", tex, S.SAMPLERTYPE_LINEAR_COLOR, -750, 250)
    _link(a, "", ta, "UVs")
    _link(b, "", tb, "UVs")
    n = _node(mat, unreal.MaterialExpressionPixelNormalWS, -750, 500)
    c = _node(mat, unreal.MaterialExpressionCameraVectorWS, -750, 600)
    op = _custom(mat, """
float v = 1.0 - UV.y;
float along = smoothstep(0.0, 0.10, v) * (1.0 - smoothstep(0.45, 1.0, v));   // 口から出て、先で消える
float face = saturate(abs(dot(normalize(N), normalize(C))));
float edge = smoothstep(0.05, 0.55, face);                                     // 筒の輪郭の線を見せない
float body = A.r * B.b * 0.55;
float line1 = A.g * (0.35 + 0.65 * B.r);
return saturate((body * 0.55 + line1 * 0.10) * along * edge * Strength);
""", unreal.CustomMaterialOutputType.CMOT_FLOAT1, ["UV", "A", "B", "N", "C", "Strength"], -400, 200)
    for src, pin, name in ((uv, "", "UV"), (ta, "RGB", "A"), (tb, "RGB", "B"), (n, "", "N"), (c, "", "C"), (strength, "", "Strength")):
        _link(src, pin, op, name)
    fade = _node(mat, unreal.MaterialExpressionDepthFade, -100, 200, fade_distance_default=18.0)
    _link(op, "", fade, "Opacity")
    col = _node(mat, unreal.MaterialExpressionVectorParameter, -300, 0, parameter_name="Color", default_value=unreal.LinearColor(7.0, 4.9, 3.0, 1.0))
    _out(col, "", P.MP_EMISSIVE_COLOR)
    _out(fade, "", P.MP_OPACITY)
    jip_setup.finish(mat)


def make_halo():
    """コウモリの目と体のまわりの光 (足し算で重ねる、ふちのぼけた丸)。Strength = 強さ"""
    mat = _fresh("M_FxHalo")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    uv = _node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    strength = _node(mat, unreal.MaterialExpressionScalarParameter, -900, 150, parameter_name="Strength", default_value=0.0)
    col = _node(mat, unreal.MaterialExpressionVectorParameter, -900, 300, parameter_name="Color", default_value=unreal.LinearColor(1.0, 0.42, 0.06, 1.0))
    c = _custom(mat, """
float d = length(UV - 0.5) * 2.0;
float soft = pow(saturate(1.0 - d), 2.4);
float core = exp(-d * d * 14.0);
return Color * (soft * 0.55 + core) * Strength;
""", unreal.CustomMaterialOutputType.CMOT_FLOAT3, ["UV", "Color", "Strength"], -500, 0)
    _link(uv, "", c, "UV")
    _link(col, "", c, "Color")
    _link(strength, "", c, "Strength")
    _out(c, "", P.MP_EMISSIVE_COLOR)
    jip_setup.finish(mat)


def run():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    src = os.path.join(jip_models._raw(), "Fx")
    jip_models._import([os.path.join(src, f) for f in sorted(os.listdir(src)) if f.endswith((".png", ".fbx"))], DEST)
    tex = {}
    for n in ("T_Fx_Puff", "T_Fx_Wind"):
        t = unreal.load_asset(DEST + "/" + n)
        t.set_editor_property("srgb", False)
        t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
        EAL.save_loaded_asset(t)
        tex[n] = t
    make_dust(tex["T_Fx_Puff"])
    make_wind(tex["T_Fx_Wind"])
    make_halo()
    for n, m in (("SM_Fx_Quad", "M_FxDust"), ("SM_Fx_Stream", "M_FxWind")):
        sm = unreal.load_asset(DEST + "/" + n)
        sm.set_material(0, unreal.load_asset(ROOT + "/Materials/" + m))
        EAL.save_loaded_asset(sm)
        b = sm.get_bounding_box()
        unreal.log("[JIP models] %s %s %s" % (n, b.min, b.max))
    unreal.log("[JIP models] FX DONE")
