"""Imports Textures_v2/*.png and makes the textured materials M_ElementV2, M_FixtureV2, M_GroundV2 and M_PlantV2.
Run Scripts\\make_materials_v2.bat with the simulator closed. Which texture goes on what: JobData/assets/surfaces.json.
"""
import os
import glob
import unreal
MAT_DIR, TEX_DIR = "/Game/Habersham4D/Materials", "/Game/Habersham4D/Textures"
MEL, EAL, AT = unreal.MaterialEditingLibrary, unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools()
X = unreal
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
log = lambda s: unreal.log("[materials_v2] " + s)
MP = unreal.MaterialProperty


def textures():
    tasks = []
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.PNG 0")      # Interchange needs the editor window
    for f in sorted(glob.glob(os.path.join(ROOT, "Textures_v2", "T_*.png"))):
        t = unreal.AssetImportTask()
        for k, v in dict(filename=f, destination_path=TEX_DIR, automated=True, replace_existing=True, save=False).items():
            t.set_editor_property(k, v)
        t.set_editor_property("factory", unreal.TextureFactory())
        tasks.append(t)
    AT.import_asset_tasks(tasks)
    for t in tasks:
        p = TEX_DIR + "/" + os.path.basename(t.get_editor_property("filename"))[:-4]
        a = EAL.load_asset(p)
        a.set_editor_property("srgb", True)
        a.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
        EAL.save_asset(p, only_if_is_dirty=False)
    log(f"{len(tasks)} textures")


def ex(m, cls, **kw):
    e = MEL.create_material_expression(m, cls, -600, 0)
    for k, v in kw.items():
        e.set_editor_property(k, v)
    return e


def link(a, out, b, inp):
    if not MEL.connect_material_expressions(a, out, b, inp):
        unreal.log_error(f"[materials_v2] link failed {a.get_name()}.{out} -> {b.get_name()}.{inp}")


def to(a, out, prop):
    if not MEL.connect_material_property(a, out, prop):
        unreal.log_error(f"[materials_v2] property failed {a.get_name()}.{out} -> {prop}")


def par(m, name, v):
    return ex(m, X.MaterialExpressionScalarParameter, parameter_name=name, default_value=v)


def vec(m, name, v):
    return ex(m, X.MaterialExpressionVectorParameter, parameter_name=name, default_value=X.LinearColor(*v, 1))


def tex(m, name, t):
    return ex(m, X.MaterialExpressionTextureObjectParameter, parameter_name=name, texture=EAL.load_asset(f"{TEX_DIR}/T_{t}"),
              sampler_type=X.MaterialSamplerType.SAMPLERTYPE_COLOR)


def custom(m, code, inputs, out=X.CustomMaterialOutputType.CMOT_FLOAT3, extra=()):
    c = ex(m, X.MaterialExpressionCustom, code=code, output_type=out)
    ins = []
    for n in inputs:
        i = X.CustomInput()
        i.set_editor_property("input_name", n)
        ins.append(i)
    c.set_editor_property("inputs", ins)
    outs = []
    for n, t in extra:
        o = X.CustomOutput()
        o.set_editor_property("output_name", n)
        o.set_editor_property("output_type", t)
        outs.append(o)
    if outs:
        c.set_editor_property("additional_outputs", outs)
    for n, (e, o) in inputs.items():
        link(e, o, c, n)
    return c


# The surface pattern is laid in the building's own directions: world position turned back by the instance's yaw.
# The face's main direction picks the plane; a sloped face (roof) runs along its eave and down its slope.
SURFACE = """
Nrm = N;
if (Amount <= 0.0 && Bump <= 0.0) return Base;
float c = cos(Yaw), s = sin(Yaw);
float3 q = float3(P.x * c + P.y * s, P.y * c - P.x * s, P.z), n = float3(N.x * c + N.y * s, N.y * c - N.x * s, N.z), a = abs(n);
float2 uv;
if (a.z > 0.5)
{
    if (a.z < 0.99) { uv = a.x > a.y ? float2(q.y, q.x * sign(n.x) / a.z) : float2(q.x, q.y * sign(n.y) / a.z); }
    else { uv = Swap > 1.5 ? q.yx : q.xy; }
}
else { uv = a.x > a.y ? float2(q.y, -q.z) : float2(q.x, -q.z); if (Swap > 0.5) { uv = uv.yx; } }
uv = uv / Cm + Rand * frac(Seed * float2(13.71, 47.3));
float2 dx = ddx(uv), dy = ddy(uv);
float edge = max(dot(dx, dx), dot(dy, dy));
if (edge > 0.25) { dx = dy = 0.02; }
float4 t = Tex.SampleGrad(TexSampler, uv, dx, dy);
float3 macro = Tex.SampleLevel(TexSampler, uv * 0.173 + 0.31, 4.5).rgb;
float3 d = lerp(1.0, t.rgb / max(Mean, 0.01), Amount) * lerp(1.0, dot(macro, 0.333) / max(dot(Mean, 0.333), 0.01), 0.35 * Amount);
if (Bump > 0.0 && edge < 0.01)
{
    float hx = Tex.SampleGrad(TexSampler, uv + dx, dx, dy).a, hy = Tex.SampleGrad(TexSampler, uv + dy, dx, dy).a;
    float3 px = ddx(P), py = ddy(P), r1 = cross(py, N), r2 = cross(N, px);
    float det = dot(px, r1);
    Nrm = normalize(abs(det) * N - sign(det) * ((hx - t.a) * r1 + (hy - t.a) * r2) * Bump);
}
return Base * d;
"""
DECODE = "float3 c = saturate(C); return lerp(pow((c + 0.055) / 1.055, 2.4), c / 12.92, step(c, 0.04045));"
F1, F3 = X.CustomMaterialOutputType.CMOT_FLOAT1, X.CustomMaterialOutputType.CMOT_FLOAT3


def new(name, ism=True, two=False):
    p = f"{MAT_DIR}/{name}"
    if EAL.does_asset_exist(p):
        EAL.delete_asset(p)
    m = AT.create_asset(name, MAT_DIR, X.Material, X.MaterialFactoryNew())
    m.set_editor_property("used_with_instanced_static_meshes", ism)
    m.set_editor_property("two_sided", two)
    m.set_editor_property("tangent_space_normal", False)
    return m, p


def done(m, p):
    MEL.recompile_material(m)
    EAL.save_asset(p, only_if_is_dirty=False)
    log("saved " + p)


def icd(m, i, v=0.8):
    return ex(m, X.MaterialExpressionPerInstanceCustomData, data_index=i, const_default_value=v)


def inst_rgb(m):
    return custom(m, "return float3(R, G, B);", dict(R=(icd(m, 0), ""), G=(icd(m, 1), ""), B=(icd(m, 2), "")))


def surface(m, base, yaw, t="concrete", tex_input=None, mean=(.5, .5, .5), **d):
    i = dict(Base=(base, ""), Tex=(tex_input or tex(m, "Tex", t), ""), P=(ex(m, X.MaterialExpressionWorldPosition), ""), N=(ex(m, X.MaterialExpressionVertexNormalWS), ""), Yaw=(yaw, ""), Seed=(yaw, ""))
    for n, v in (("Cm", 100), ("Amount", 0), ("Bump", 0), ("Swap", 0), ("Rand", 0)):
        i[n] = (par(m, n, d.get(n, v)), "")
    i["Mean"] = (vec(m, "Mean", mean), "RGB")
    if isinstance(yaw, X.MaterialExpressionPerInstanceCustomData):
        i["Seed"] = (ex(m, X.MaterialExpressionPerInstanceRandom), "")
    c = custom(m, SURFACE, i, F3, [("Nrm", F3)])
    to(c, "Nrm", MP.MP_NORMAL)
    return c


def element():
    m, p = new("M_ElementV2")
    rgb = inst_rgb(m)
    c = surface(m, rgb, icd(m, 3, 0.0))
    to(c, "return", MP.MP_BASE_COLOR)
    to(par(m, "Roughness", .85), "", MP.MP_ROUGHNESS)
    to(par(m, "Specular", .5), "", MP.MP_SPECULAR)
    to(custom(m, "return C * G;", dict(C=(rgb, ""), G=(par(m, "Glow", 0), ""))), "", MP.MP_EMISSIVE_COLOR)
    done(m, p)


def fixture():
    """Own models: UV0 = (roughness, metallic), or below 0 to use the material's values."""
    m, p = new("M_FixtureV2", two=True)
    vc, uv = ex(m, X.MaterialExpressionVertexColor), ex(m, X.MaterialExpressionTextureCoordinate)
    alb = custom(m, "return A * B;", dict(A=(custom(m, DECODE, dict(C=(vc, ""))), ""), B=(inst_rgb(m), "")))
    c = surface(m, alb, icd(m, 3, 0.0))
    to(c, "return", MP.MP_BASE_COLOR)
    to(custom(m, "return UV.x < 0.0 ? R : max(UV.x, 0.04);", dict(UV=(uv, ""), R=(par(m, "Roughness", .38), "")), F1), "", MP.MP_ROUGHNESS)
    to(custom(m, "return saturate(UV.y);", dict(UV=(uv, "")), F1), "", MP.MP_METALLIC)
    to(par(m, "Specular", .5), "", MP.MP_SPECULAR)
    to(custom(m, "return C * float3(1.0, 0.93, 0.8) * A * G;", dict(C=(alb, ""), A=(vc, "A"), G=(par(m, "Glow", 0), ""))), "", MP.MP_EMISSIVE_COLOR)
    done(m, p)


def plant():
    """Leaves let light through. UV0.x: roughness; vertex alpha: how much light comes through (0 for bark)."""
    m, p = new("M_PlantV2", two=True)
    m.set_editor_property("shading_model", X.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    vc = ex(m, X.MaterialExpressionVertexColor)
    alb = custom(m, "return A * B;", dict(A=(custom(m, DECODE, dict(C=(vc, ""))), ""), B=(inst_rgb(m), "")))
    to(alb, "", MP.MP_BASE_COLOR)
    to(custom(m, "return C * T * float3(0.75, 0.85, 0.35);", dict(C=(alb, ""), T=(vc, "A"))), "", MP.MP_SUBSURFACE_COLOR)
    to(custom(m, "return N;", dict(N=(ex(m, X.MaterialExpressionVertexNormalWS), ""))), "", MP.MP_NORMAL)
    to(custom(m, "return UV.x < 0.0 ? 0.6 : UV.x;", dict(UV=(ex(m, X.MaterialExpressionTextureCoordinate), "")), F1), "", MP.MP_ROUGHNESS)
    to(par(m, "Specular", .3), "", MP.MP_SPECULAR)
    done(m, p)


def ground():
    """The draped surfaces and the terrain: green vertex colors get grass, the others the surface's own texture."""
    m, p = new("M_GroundV2", ism=False, two=True)
    vc, wet = ex(m, X.MaterialExpressionVertexColor), par(m, "Wet", 0)
    zero = ex(m, X.MaterialExpressionConstant, r=0.0)
    soil = surface(m, vc, zero, "dirt", mean=(0.3492, 0.2274, 0.1411), Cm=250, Amount=.85, Bump=.8)
    g = custom(m, """
float green = saturate((Base.g / max(Base.r, 0.001) - 1.02) * 12.0) * GrassOn;
if (green <= 0.0) return Soil;
float2 uv = P.xy / 61.0;
float3 t = Tex.Sample(TexSampler, uv).rgb, u = Tex.SampleLevel(TexSampler, uv * 0.131 + 0.4, 5).rgb, w = Tex.SampleLevel(TexSampler, uv * 0.017, 5).rgb;
float3 mean = float3(0.075, 0.115, 0.024);
return lerp(Soil, Base * lerp(1.0, t / mean, 0.75) * lerp(1.0, dot(u, 0.333) / 0.071, 0.7) * lerp(1.0, dot(w, 0.333) / 0.071, 0.9), green);
""", dict(Base=(vc, ""), Soil=(soil, "return"), Tex=(tex(m, "Grass", "grass"), ""), P=(ex(m, X.MaterialExpressionWorldPosition), ""), GrassOn=(par(m, "GrassOn", 1), "")))
    to(custom(m, "return C * lerp(1.0, 0.55, W);", dict(C=(g, ""), W=(wet, ""))), "", MP.MP_BASE_COLOR)
    to(custom(m, "return lerp(R, 0.3, W);", dict(R=(par(m, "Roughness", .95), ""), W=(wet, "")), F1), "", MP.MP_ROUGHNESS)
    to(custom(m, "return lerp(0.25, 0.5, W);", dict(W=(wet, "")), F1), "", MP.MP_SPECULAR)
    done(m, p)


textures()
element()
fixture()
plant()
ground()
log("done")
