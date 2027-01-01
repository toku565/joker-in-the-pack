"""
Joker in the Pack - エディタ用のアセット自動生成。

エディタの「出力ログ」で Python に切り替えて
    import jip_setup; jip_setup.setup(force=True)
と打つと作り直せる。

作るもの
  /Game/JokerInThePack/Textures/T_CardAtlas, T_PileSurface  (RawAssets/Textures/*.png から取り込み)
  /Game/JokerInThePack/Materials/M_Card   カード (インスタンスごとの絵柄・汚れ・ハイライト)
  /Game/JokerInThePack/Materials/M_Pile   山の塊 (カードが詰まった表面)
  /Game/JokerInThePack/Materials/M_Solid  単色 (部屋・小物用。Color/Roughness/Metallic/Emissive)
  /Game/JokerInThePack/Maps/L_Casino      空のマップ (中身は C++ が実行時に組み立てる)
"""
import os

import unreal

ROOT = "/Game/JokerInThePack"
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary

CARD_HLSL = r"""
float isBack = step(0.5, Flags.g);
float isEdge = step(0.5, Flags.b);
float idx = floor(lerp(Front, Back, isBack) + 0.5);
float col = fmod(idx, 14.0);
float row = floor(idx / 14.0);
float2 auv = (float2(col, row) + 0.03 + saturate(UV) * 0.94) * float2(1.0 / 14.0, 1.0 / 10.0);
float3 c = Texture2DSample(Atlas, AtlasSampler, auv).rgb;
float n = frac(sin(dot(floor(UV * float2(63.0, 88.0)), float2(12.9898, 78.233))) * 43758.5453);
float grime = Wear * (0.22 + 0.28 * n);
c = lerp(c, c * float3(0.80, 0.72, 0.58), grime);
c = lerp(c, float3(0.90, 0.88, 0.82) * (1.0 - 0.15 * Wear), isEdge);
float rough = lerp(0.30, 0.72, Wear);
return float4(c, rough);
"""

CASINO_HLSL = r"""
float3 wp = WP;
float3 n = normalize(N);
float3 col = float3(0.1, 0.02, 0.03);
float rough = 0.9;
float metal = 0.0;
float3 gold = float3(0.55, 0.38, 0.12);
if (Mode < 0.5)
{
    // 床: カジノのじゅうたん (ワインレッドに、金の菱形の格子と小さな花)
    float2 p = wp.xy / 100.0;
    float2 f = frac(p) - 0.5;
    float d = abs(f.x) + abs(f.y);
    float2 g = frac(p + 0.5) - 0.5;
    float r = length(g);
    float3 base = float3(0.04, 0.003, 0.007);
    float3 deep = float3(0.016, 0.0015, 0.003);
    float3 gl = float3(0.13, 0.08, 0.016);
    col = base;
    col = lerp(col, deep, smoothstep(0.34, 0.30, d));
    col = lerp(col, gl, (1.0 - smoothstep(0.012, 0.03, abs(d - 0.5))) * 0.9);
    col = lerp(col, gl * 0.6, (1.0 - smoothstep(0.010, 0.025, abs(d - 0.34))) * 0.7);
    col = lerp(col, gl * 0.8, 1.0 - smoothstep(0.05, 0.075, length(f)));
    col = lerp(col, gl * 0.7, 1.0 - smoothstep(0.045, 0.06, r));
    float fib = frac(sin(dot(floor(wp.xy * 1.5), float2(12.9898, 78.233))) * 43758.5453);
    float low = frac(sin(dot(floor(wp.xy / 140.0), float2(41.3, 17.7))) * 9341.7);
    col *= (0.85 + 0.3 * fib) * (0.9 + 0.2 * low);
    rough = 0.97;
}
else if (Mode < 1.5)
{
    // 壁: 下は木の羽目板、金の手すり、上は金の模様の入った深紅の壁紙
    float u = (abs(n.x) > 0.5) ? wp.y : wp.x;
    float z = wp.z;
    if (z < 105.0)
    {
        float pu = frac(u / 90.0);
        float pz = z / 105.0;
        float frame = saturate(step(pu, 0.07) + step(0.93, pu) + step(pz, 0.08) + step(0.9, pz));
        float grain = 0.75 + 0.5 * frac(sin(dot(floor(float2(u * 0.5, z * 12.0)), float2(12.9898, 78.233))) * 43758.5453);
        col = float3(0.075, 0.032, 0.013) * grain * lerp(0.7, 1.6, frame);
        rough = 0.4;
    }
    else if (z < 114.0)
    {
        col = gold;
        metal = 0.8;
        rough = 0.3;
    }
    else
    {
        float3 paper = float3(0.085, 0.010, 0.020);
        float3 motif = float3(0.22, 0.14, 0.05);
        float2 q = float2(u / 44.0, z / 64.0);
        q.x += 0.5 * abs(fmod(floor(q.y), 2.0));
        float2 c = frac(q) - 0.5;
        float m = c.x * c.x * 7.0 + c.y * c.y * 2.6;
        float shape = 1.0 - smoothstep(0.10, 0.14, m);
        float inner = 1.0 - smoothstep(0.02, 0.05, m);
        float stripe = step(frac(u / 22.0), 0.04);
        col = paper;
        col = lerp(col, paper * 1.5, stripe * 0.6);
        col = lerp(col, motif, shape * 0.85);
        col = lerp(col, paper * 1.3, inner * 0.7);
        float fab = frac(sin(dot(floor(float2(u, z) * 1.2), float2(12.9898, 78.233))) * 43758.5453);
        col *= 0.9 + 0.2 * fab;
        rough = 0.7;
    }
}
else
{
    // 天井: 格天井 (金の縁取りの四角いくぼみ)
    float2 f = frac(wp.xy / 200.0) - 0.5;
    float b = max(abs(f.x), abs(f.y));
    col = float3(0.03, 0.026, 0.032);
    col = lerp(col, gold * 0.35, step(0.46, b));
    col = lerp(col, col * 0.6, smoothstep(0.40, 0.30, b));
    rough = 0.75;
}
"""

PILE_HLSL = r"""
// 上向きの面: 表面は本物のカードで覆うので、塊はすき間から見える「奥の影」として暗く1枚だけ貼る
// (2枚を重ねて混ぜると、カードが透けて重なったように見えてしまう)
// ただし、カードを置いていない所 (遠く・背後。マスクが 1 に近い所) では、塊がそのまま「カードの山」に見えるよう明るく貼る
float2 muv = (WP.xy - MX.xy) * MS.xy;
float farAmt = Texture2DSample(Mask, MaskSampler, muv).r;
float3 top = Texture2DSample(Tex, TexSampler, WP.xy / 120.0).rgb * lerp(0.36, 2.0, farAmt);

// 急な面 (ブロアーで掘った穴の壁など): 本物のカードで覆いきれず、真上から貼った模様が縦に伸びて
// 「何も無い所」に見えてしまう。積み重なったカードの断面 (横向きのカードの縁が層になった壁) として描く
float3 n = normalize(N);
float2 h2 = normalize(float2(n.x, n.y) + 1e-4);
float along = WP.x * -h2.y + WP.y * h2.x;               // 壁に沿った横方向
float3 side = Texture2DSample(Tex, TexSampler, float2(along, WP.z * 3.0) / 120.0).rgb; // 縦につぶして層らしく
float layer = floor(WP.z / 0.7);
float jitter = frac(sin(layer * 12.9898 + floor(along / 9.0) * 4.1414) * 43758.5453);
float3 edge = lerp(float3(0.80, 0.76, 0.66), side, 0.45) * (0.62 + 0.22 * jitter); // カードの縁の白っぽい色
float f = frac(WP.z / 0.7);
float groove = lerp(0.6, 1.0, smoothstep(0.0, 0.15, f) * smoothstep(1.0, 0.85, f)); // 層と層のすき間を少し暗く
side = edge * groove * 0.75;

float w = smoothstep(0.45, 0.8, abs(n.z)); // 1 = 上向き、0 = 壁
return lerp(side, top, w);
"""


def _content_file(asset_path):
    rel = asset_path.replace("/Game/", "", 1) + ".uasset"
    return os.path.join(unreal.Paths.project_content_dir(), rel)


def _exists(asset_path):
    return os.path.exists(_content_file(asset_path))


def _log(msg):
    unreal.log("[JIP] " + msg)


def import_texture(filename, name, force):
    dest = ROOT + "/Textures"
    path = dest + "/" + name
    if _exists(path) and not force:
        # 元画像のほうが新しければ取り込み直す
        if not (os.path.exists(filename) and os.path.getmtime(filename) > os.path.getmtime(_content_file(path))):
            return unreal.load_asset(path)
    if not os.path.exists(filename):
        unreal.log_error("[JIP] missing source image: " + filename)
        return None
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    AT.import_asset_tasks([task])
    tex = unreal.load_asset(path)
    if tex:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
        tex.set_editor_property("never_stream", True)
        EAL.save_loaded_asset(tex)
        _log("imported " + path)
    return tex


def import_sounds(raw_dir, force):
    """RawAssets/Sounds/*.wav を /Game/JokerInThePack/Sounds に取り込む (元ファイルが新しければ取り込み直す)"""
    if not os.path.isdir(raw_dir):
        return
    dest = ROOT + "/Sounds"
    tasks = []
    for fn in sorted(os.listdir(raw_dir)):
        if not fn.lower().endswith(".wav"):
            continue
        name = os.path.splitext(fn)[0]
        src = os.path.join(raw_dir, fn)
        path = dest + "/" + name
        if _exists(path) and not force and os.path.getmtime(src) <= os.path.getmtime(_content_file(path)):
            continue
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", src)
        task.set_editor_property("destination_path", dest)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", True)
        tasks.append(task)
    if tasks:
        AT.import_asset_tasks(tasks)
        _log("imported %d sounds" % len(tasks))
    # タイトルの曲と環境音はループ再生。ゲーム中の曲 (S_Music, S_Music2..) は1回ずつ流して、次の曲へ移る
    loop = {"S_MusicTitle": True, "S_Ambient": True, "S_Music": False, "S_Music2": False, "S_Music3": False, "S_Music4": False}
    for name, want in loop.items():
        path = dest + "/" + name
        if _exists(path):
            wave = EAL.load_asset(path)
            if wave and bool(wave.get_editor_property("looping")) != want:
                wave.set_editor_property("looping", want)
                EAL.save_loaded_asset(wave)
                _log("looping %s %s" % ("on" if want else "off", name))


def new_material(name, force):
    path = ROOT + "/Materials/" + name
    if _exists(path):
        if not force:
            return None
        EAL.delete_asset(path)
    return AT.create_asset(name, ROOT + "/Materials", unreal.Material, unreal.MaterialFactoryNew())


def custom_node(mat, code, output_type, input_names, x, y):
    node = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("output_type", output_type)
    inputs = []
    for n in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        inputs.append(ci)
    node.set_editor_property("inputs", inputs)
    return node


def mask(mat, src, r, g, b, a, x, y):
    m = MEL.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", r)
    m.set_editor_property("g", g)
    m.set_editor_property("b", b)
    m.set_editor_property("a", a)
    MEL.connect_material_expressions(src, "", m, "")
    return m


def finish(mat):
    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat)
    _log("created " + mat.get_path_name())


def make_card_material(atlas, force):
    mat = new_material("M_Card", force)
    if mat is None:
        return
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)

    tex = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, -1000, 0)
    tex.set_editor_property("parameter_name", "Atlas")
    if atlas:
        tex.set_editor_property("texture", atlas)
    uv = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1000, -200)
    vc = MEL.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1000, -400)
    data = []
    for i in range(4):
        e = MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -1000, 200 + i * 100)
        e.set_editor_property("data_index", i)
        data.append(e)

    c = custom_node(mat, CARD_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                    ["UV", "Flags", "Front", "Back", "Wear", "Atlas"], -600, 0)
    MEL.connect_material_expressions(uv, "", c, "UV")
    MEL.connect_material_expressions(vc, "", c, "Flags")
    MEL.connect_material_expressions(data[0], "", c, "Front")
    MEL.connect_material_expressions(data[1], "", c, "Back")
    MEL.connect_material_expressions(data[2], "", c, "Wear")
    MEL.connect_material_expressions(tex, "", c, "Atlas")

    rgb = mask(mat, c, True, True, True, False, -300, 0)
    rough = mask(mat, c, False, False, False, True, -300, 150)
    MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # 狙っているカードを光らせる (カスタムデータ 3 番)
    glow_col = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, 400)
    glow_col.set_editor_property("constant", unreal.LinearColor(0.6, 0.42, 0.08, 1.0))
    mul = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 400)
    MEL.connect_material_expressions(data[3], "", mul, "A")
    MEL.connect_material_expressions(glow_col, "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # 両面表示 + 頂点法線をワールド空間でそのまま使う (三角形の巻き順に依存しない)
    nrm = MEL.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -300, 600)
    MEL.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)
    finish(mat)


def make_pile_material(pile_tex, force):
    mat = new_material("M_Pile", force)
    if mat is None:
        return
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("tangent_space_normal", False)

    tex = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, -900, 0)
    tex.set_editor_property("parameter_name", "Tex")
    if pile_tex:
        tex.set_editor_property("texture", pile_tex)
    wp = MEL.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -900, -200)
    vn = MEL.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -900, 200)
    # 遠く・背後など、カードを置いていない所を明るくするためのマスク (80x80。ゲームが毎回書き換える)
    mask = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, -900, 400)
    mask.set_editor_property("parameter_name", "FarMask")
    mx = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, 600)
    mx.set_editor_property("parameter_name", "MaskOrigin")  # (原点X, 原点Y, 0)
    mx.set_editor_property("default_value", unreal.LinearColor(-800.0, -800.0, 0.0, 1.0))
    ms = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, 800)
    ms.set_editor_property("parameter_name", "MaskScale")  # (1/幅, 1/奥行, 0)。ベクトルパラメータは RGB の 3 成分だけが渡る
    ms.set_editor_property("default_value", unreal.LinearColor(1.0 / 1600.0, 1.0 / 1600.0, 0.0, 1.0))
    c = custom_node(mat, PILE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, ["WP", "Tex", "N", "Mask", "MX", "MS"], -500, 0)
    MEL.connect_material_expressions(wp, "", c, "WP")
    MEL.connect_material_expressions(tex, "", c, "Tex")
    MEL.connect_material_expressions(vn, "", c, "N")
    MEL.connect_material_expressions(mask, "", c, "Mask")
    MEL.connect_material_expressions(mx, "", c, "MX")
    MEL.connect_material_expressions(ms, "", c, "MS")
    MEL.connect_material_property(c, "", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 200)
    rough.set_editor_property("r", 0.62)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    nrm = MEL.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -300, 400)
    MEL.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)
    finish(mat)


def make_solid_material(force):
    mat = new_material("M_Solid", force)
    if mat is None:
        return
    color = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -200)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(0.5, 0.5, 0.5, 1.0))
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 0)
    rough.set_editor_property("parameter_name", "Roughness")
    rough.set_editor_property("default_value", 0.6)
    metal = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 120)
    metal.set_editor_property("parameter_name", "Metallic")
    metal.set_editor_property("default_value", 0.0)
    emis = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, 260)
    emis.set_editor_property("parameter_name", "Emissive")
    emis.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    MEL.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(emis, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(mat)


def make_casino_material(force):
    """床・壁・天井の柄 (ワールド座標から描く。Mode: 0 = 床 / 1 = 壁 / 2 = 天井)"""
    mat = new_material("M_Casino", force)
    if mat is None:
        return
    wp = MEL.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -900, -200)
    vn = MEL.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -900, 0)
    mode = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 200)
    mode.set_editor_property("parameter_name", "Mode")
    mode.set_editor_property("default_value", 0.0)
    ins = ["WP", "N", "Mode"]
    c1 = custom_node(mat, CASINO_HLSL + "\nreturn float4(col, rough);", unreal.CustomMaterialOutputType.CMOT_FLOAT4, ins, -500, 0)
    c2 = custom_node(mat, CASINO_HLSL + "\nreturn metal;", unreal.CustomMaterialOutputType.CMOT_FLOAT1, ins, -500, 300)
    for c in (c1, c2):
        MEL.connect_material_expressions(wp, "", c, "WP")
        MEL.connect_material_expressions(vn, "", c, "N")
        MEL.connect_material_expressions(mode, "", c, "Mode")
    rgb = mask(mat, c1, True, True, True, False, -250, 0)
    rough = mask(mat, c1, False, False, False, True, -250, 150)
    MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(c2, "", unreal.MaterialProperty.MP_METALLIC)
    finish(mat)


def fix_solid_usage():
    """M_Solid と M_Glass を ISM (インスタンス描画) でも使えるようにする (使用フラグが無いと、実行時に仮のマテリアルに置き換わる)"""
    for name in ("M_Solid", "M_Glass"):
        mat = unreal.load_asset(ROOT + "/Materials/" + name)
        if mat is None or mat.get_editor_property("used_with_instanced_static_meshes"):
            continue
        mat.set_editor_property("used_with_instanced_static_meshes", True)
        MEL.recompile_material(mat)
        EAL.save_loaded_asset(mat)
        _log(name + ": enabled instanced static mesh usage")


def make_glass_material(force):
    mat = new_material("M_Glass", force)
    if mat is None:
        return
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    color = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -200)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(0.6, 0.85, 1.0, 1.0))
    opacity = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 0)
    opacity.set_editor_property("parameter_name", "Opacity")
    opacity.set_editor_property("default_value", 0.16)
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 120)
    rough.set_editor_property("r", 0.05)
    MEL.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    finish(mat)


def make_card_mesh(force):
    """カードのメッシュを Nanite 付きアセットとして作る (C++ の UJIPAssetLibrary を呼ぶ)"""
    path = ROOT + "/Meshes/SM_Card"
    if _exists(path) and not force:
        return
    card_mat = unreal.load_asset(ROOT + "/Materials/M_Card")
    mesh = unreal.JIPAssetLibrary.build_card_mesh_asset(path, card_mat)
    if mesh:
        EAL.save_loaded_asset(mesh)
        _log("created " + path + " (Nanite)")
    else:
        unreal.log_error("[JIP] failed to build " + path)


# アセットの作り方を変えたら上げる。上がっていたら関係するアセットを作り直す
ASSET_VERSION = 8  # 8: ジョーカーを10種にして、アトラスの絵を作り直した。7: 7: カードの角の丸みを 4 → 1 区分 (三角形 80 → 32)。5: 山の塊に「カードを置いていない所を明るくするマスク」を追加。4: 山の塊の急な面をカードの断面として描く


def _version_file():
    return os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "jip_assets_version.txt")


def _read_version():
    try:
        with open(_version_file(), "r", encoding="utf-8") as f:
            return int(f.read().strip())
    except Exception:  # noqa: BLE001
        return 1


def make_map(force):
    path = ROOT + "/Maps/L_Casino"
    if os.path.exists(_content_file(path).replace(".uasset", ".umap")):
        return  # マップは空なので作り直さない
    world = AT.create_asset("L_Casino", ROOT + "/Maps", unreal.World, unreal.WorldFactory())
    if world:
        EAL.save_loaded_asset(world)
        _log("created " + path)


def setup(force=False):
    raw = os.path.join(unreal.Paths.project_dir(), "RawAssets", "Textures")
    upgrade = _read_version() < ASSET_VERSION
    if upgrade:
        _log("asset version upgrade -> %d" % ASSET_VERSION)
    with unreal.ScopedSlowTask(6, "Joker in the Pack: creating assets") as task:
        task.make_dialog(False)
        task.enter_progress_frame(1)
        atlas = import_texture(os.path.join(raw, "T_CardAtlas.png"), "T_CardAtlas", force or upgrade)
        task.enter_progress_frame(1)
        pile = import_texture(os.path.join(raw, "T_PileSurface.png"), "T_PileSurface", force)
        task.enter_progress_frame(1)
        make_card_material(atlas, force or upgrade)
        make_pile_material(pile, force or upgrade)
        task.enter_progress_frame(1)
        make_solid_material(force)
        make_glass_material(force)
        make_casino_material(force)
        fix_solid_usage()
        task.enter_progress_frame(1)
        make_card_mesh(force or upgrade)
        task.enter_progress_frame(1)
        make_map(force)
    import_sounds(os.path.join(unreal.Paths.project_dir(), "RawAssets", "Sounds"), force)
    try:
        with open(_version_file(), "w", encoding="utf-8") as f:
            f.write(str(ASSET_VERSION))
    except Exception as e:  # noqa: BLE001
        unreal.log_warning("[JIP] could not write version file: %s" % e)
    _log("asset setup done")
