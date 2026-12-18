"""Makes the project's assets that cannot be plain text: the materials and the empty map.

Run once after the first build, and again whenever this file changes:
    Scripts\\make_assets.bat
Everything it makes is rebuilt from scratch, so the assets always match this script.
"""
import unreal

AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = None  # set below
EAL = unreal.EditorAssetLibrary
MAT_DIR = "/Game/Habersham4D/Materials"
MAP_PATH = "/Game/Habersham4D/Maps/Site"


def log(msg):
    unreal.log("[make_assets] " + msg)


class _CheckedMEL:
    """MaterialEditingLibrary, but a failed connection is logged instead of passing silently."""
    def __getattr__(self, name):
        fn = getattr(unreal.MaterialEditingLibrary, name)
        if not name.startswith("connect_"):
            return fn
        def wrapped(*a):
            ok = fn(*a)
            if ok is False:
                unreal.log_warning(f"[make_assets] {name} failed: {[getattr(x, 'get_name', lambda: x)() for x in a]}")
            return ok
        return wrapped


MEL = _CheckedMEL()


def fresh_material(name):
    path = f"{MAT_DIR}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return AT.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew()), path


def expr(m, cls, x, y, **props):
    e = MEL.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        try:
            e.set_editor_property(k, v)
        except Exception as ex:  # keep going: a renamed property should not stop the rest
            log(f"could not set {cls.__name__}.{k}: {ex}")
    return e


def scalar(m, name, value, x, y):
    return expr(m, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def instance_rgb(m, x, y):
    """Red, green and blue from per-instance custom data 0-2 (set by AHabershamElements)."""
    chans = [expr(m, unreal.MaterialExpressionPerInstanceCustomData, x, y + i * 90,
                  data_index=i, const_default_value=0.8) for i in range(3)]
    rg = expr(m, unreal.MaterialExpressionAppendVector, x + 220, y + 20)
    MEL.connect_material_expressions(chans[0], "", rg, "A")
    MEL.connect_material_expressions(chans[1], "", rg, "B")
    rgb = expr(m, unreal.MaterialExpressionAppendVector, x + 400, y + 80)
    MEL.connect_material_expressions(rg, "", rgb, "A")
    MEL.connect_material_expressions(chans[2], "", rgb, "B")
    return rgb


def finish(m, path):
    MEL.recompile_material(m)
    EAL.save_asset(path, only_if_is_dirty=False)
    log("saved " + path)


def make_element():
    m, path = fresh_material("M_Element")
    m.set_editor_property("used_with_instanced_static_meshes", True)
    rgb = instance_rgb(m, -900, -100)
    MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(scalar(m, "Roughness", 0.85, -400, 150), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(scalar(m, "Specular", 0.5, -400, 250), "", unreal.MaterialProperty.MP_SPECULAR)
    glow = scalar(m, "Glow", 0.0, -600, 350)
    mul = expr(m, unreal.MaterialExpressionMultiply, -300, 350)
    MEL.connect_material_expressions(rgb, "", mul, "A")
    MEL.connect_material_expressions(glow, "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(m, path)


def make_glass():
    m, path = fresh_material("M_Glass")
    m.set_editor_property("used_with_instanced_static_meshes", True)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    try:
        m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as ex:
        log(f"translucency lighting mode left at default: {ex}")
    rgb = instance_rgb(m, -900, -100)
    MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(scalar(m, "Opacity", 0.55, -400, 150), "", unreal.MaterialProperty.MP_OPACITY)
    MEL.connect_material_property(scalar(m, "Roughness", 0.15, -400, 250), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(scalar(m, "Specular", 0.8, -400, 350), "", unreal.MaterialProperty.MP_SPECULAR)
    finish(m, path)


def make_ground():
    m, path = fresh_material("M_Ground")
    m.set_editor_property("two_sided", True)
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, -100)
    # Wet (rain): darker and shinier. Dry (0) is the plain vertex color, roughness 1, specular 0.2.
    wet = scalar(m, "Wet", 0.0, -900, 250)

    def mix(a, b, y):
        e = expr(m, unreal.MaterialExpressionLinearInterpolate, -400, y, const_a=a, const_b=b)
        MEL.connect_material_expressions(wet, "", e, "Alpha")
        return e
    dark = expr(m, unreal.MaterialExpressionMultiply, -200, -100)
    MEL.connect_material_expressions(vc, "", dark, "A")
    MEL.connect_material_expressions(mix(1.0, 0.55, 0), "", dark, "B")
    MEL.connect_material_property(dark, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(mix(1.0, 0.3, 150), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(mix(0.2, 0.5, 300), "", unreal.MaterialProperty.MP_SPECULAR)
    finish(m, path)


def vertex_color(m, x, y):
    return expr(m, unreal.MaterialExpressionVertexColor, x, y)


SRGB_DECODE = """
// The fixture models' vertex bytes hold the sRGB-encoded albedo (GlbMeshes.cpp): decode it here.
// A linear albedo in a byte had too few steps for dark colors such as black shingles.
float3 c = saturate(C);
return lerp(pow((c + 0.055) / 1.055, 2.4), c / 12.92, step(c, 0.04045));
"""


def model_albedo(m, vc, x, y):
    """Linear albedo of a fixture model from its vertex color bytes."""
    custom = expr(m, unreal.MaterialExpressionCustom, x, y, code=SRGB_DECODE,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="SrgbDecode")
    ci = unreal.CustomInput()
    ci.set_editor_property("input_name", "C")
    custom.set_editor_property("inputs", [ci])
    MEL.connect_material_expressions(vc, "", custom, "C")
    return custom


def make_fixture():
    """Fixture models: albedo = vertex color x instance color; vertex alpha is the glow amount."""
    m, path = fresh_material("M_Fixture")
    m.set_editor_property("used_with_instanced_static_meshes", True)
    m.set_editor_property("two_sided", True)
    vc = vertex_color(m, -1100, -300)
    rgb = instance_rgb(m, -1100, -100)
    albedo = expr(m, unreal.MaterialExpressionMultiply, -500, -200)
    MEL.connect_material_expressions(model_albedo(m, vc, -800, -300), "", albedo, "A")
    MEL.connect_material_expressions(rgb, "", albedo, "B")
    MEL.connect_material_property(albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -300, 150)
    MEL.connect_material_expressions(scalar(m, "Roughness", 0.38, -700, 120), "", rough, "A")
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionConstant, -700, 200, r=0.2), "", rough, "B")
    MEL.connect_material_expressions(vc, "A", rough, "Alpha")
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(scalar(m, "Specular", 0.6, -400, 280), "", unreal.MaterialProperty.MP_SPECULAR)
    # emission = albedo x warm white x vertex alpha x Glow
    warm = expr(m, unreal.MaterialExpressionConstant3Vector, -700, 380, constant=unreal.LinearColor(1.0, 0.93, 0.8, 1.0))
    e1 = expr(m, unreal.MaterialExpressionMultiply, -500, 380)
    MEL.connect_material_expressions(albedo, "", e1, "A")
    MEL.connect_material_expressions(warm, "", e1, "B")
    e2 = expr(m, unreal.MaterialExpressionMultiply, -350, 420)
    MEL.connect_material_expressions(e1, "", e2, "A")
    MEL.connect_material_expressions(vc, "A", e2, "B")
    e3 = expr(m, unreal.MaterialExpressionMultiply, -200, 460)
    MEL.connect_material_expressions(e2, "", e3, "A")
    MEL.connect_material_expressions(scalar(m, "Glow", 0.0, -400, 520), "", e3, "B")
    MEL.connect_material_property(e3, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(m, path)


def make_fixture_glass():
    """Models with glass (windows, v2 patio doors): vertex alpha below 1 is the glass opacity."""
    m, path = fresh_material("M_FixtureGlass")
    m.set_editor_property("used_with_instanced_static_meshes", True)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    try:
        m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as ex:
        log(f"translucency lighting mode left at default: {ex}")
    vc = vertex_color(m, -1100, -300)
    rgb = instance_rgb(m, -1100, -100)
    albedo = expr(m, unreal.MaterialExpressionMultiply, -500, -200)
    MEL.connect_material_expressions(model_albedo(m, vc, -800, -300), "", albedo, "A")
    MEL.connect_material_expressions(rgb, "", albedo, "B")
    MEL.connect_material_property(albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(vc, "A", unreal.MaterialProperty.MP_OPACITY)
    rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -300, 150)
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionConstant, -700, 120, r=0.08), "", rough, "A")
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionConstant, -700, 200, r=0.5), "", rough, "B")
    MEL.connect_material_expressions(vc, "A", rough, "Alpha")
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    finish(m, path)


SKY_HLSL = """
// Godot's ProceduralSkyMaterial (main.gd colors, default curves: sky 0.15, ground 0.02), linear.
// Dir is the camera vector (surface to eye), so the view direction is -Dir.
float y = clamp(-Dir.z, -1.0, 1.0);
float va = acos(y);
float3 top = float3(0.159, 0.337, 0.624);
float3 hor = float3(0.693, 0.768, 0.823);
float3 ghor = float3(0.578, 0.552, 0.491);
float3 gbot = float3(0.266, 0.238, 0.181);
float cs = 1.0 - va / 1.5707963;
float3 up = lerp(hor, top, saturate(1.0 - pow(saturate(1.0 - cs), 1.0 / 0.15))) * Brightness;
float cg = (va - 1.5707963) / 1.5707963;
float3 lo = lerp(ghor, gbot, saturate(1.0 - pow(saturate(1.0 - cg), 1.0 / 0.02))) * GroundBrightness;
// Time of day (all zero in the standard daylight, which then matches the picture above exactly).
float3 V = -Dir;
float s = saturate(dot(normalize(V), normalize(SunDir + float3(0, 0, 1e-4))));
float low = pow(saturate(1.0 - abs(y) * 2.2), 2.0);
up = lerp(up, float3(1.0, 0.42, 0.14) * Brightness * 1.3, Sunset * low * (0.25 + 0.75 * pow(s, 4.0)));
float disk = smoothstep(0.99990, 0.99996, s) * 40.0 + pow(s, 900.0) * 3.0;
up += SunDisk * disk * lerp(float3(1.0, 0.95, 0.85), float3(1.0, 0.5, 0.2), Sunset) * saturate(y * 30.0 + 0.3);
if (Stars > 0.0)
{
    float3 c = floor(V * 260.0);
    float h = frac(sin(dot(c, float3(12.9898, 78.233, 37.719))) * 43758.5453);
    up += Stars * step(0.9982, h) * frac(h * 7919.0) * 0.5 * saturate(y * 5.0);
}
float3 clear_sky = y >= 0.0 ? up : lo;
float3 cloud = float3(0.44, 0.47, 0.50) * (0.62 + 0.25 * sin(V.x * 9.0 + 3.0 * V.y) * sin(V.y * 7.0 - 2.0 * V.x) * saturate(y * 2.0) + 0.25 * saturate(1.0 - abs(y) * 3.0));
return lerp(clear_sky, cloud * (y >= 0.0 ? Brightness : GroundBrightness * 0.8), Overcast);
"""


def make_sky():
    """Godot's procedural sky colors (linear) as an unlit gradient on the inside of a big sphere."""
    m, path = fresh_material("M_Sky")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    # NOT marked as a sky material (is_sky). With one in the scene, the sky light captures only the sky-marked
    # meshes; the dome is kept out of that capture, so nothing was captured and shade went near black in the
    # packaged program (the editor build kept a stale capture from its first frames, which hid it).
    # The haze that once greyed the dome is off (SetAerialPespectiveViewDistanceScale 0, Habersham4DGameMode.cpp).
    cam = expr(m, unreal.MaterialExpressionCameraVectorWS, -700, 0)
    custom = expr(m, unreal.MaterialExpressionCustom, -300, 0, code=SKY_HLSL,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="SkyGradient")
    ins = []
    for name in ("Dir", "Brightness", "GroundBrightness", "Sunset", "SunDisk", "Stars", "Overcast", "SunDir"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    MEL.connect_material_expressions(cam, "", custom, "Dir")
    MEL.connect_material_expressions(scalar(m, "Brightness", 2.5, -700, 150), "", custom, "Brightness")
    MEL.connect_material_expressions(scalar(m, "GroundBrightness", 3.6, -700, 250), "", custom, "GroundBrightness")
    for i, name in enumerate(("Sunset", "SunDisk", "Stars", "Overcast")):
        MEL.connect_material_expressions(scalar(m, name, 0.0, -700, 350 + i * 100), "", custom, name)
    sun = expr(m, unreal.MaterialExpressionVectorParameter, -700, 800, parameter_name="SunDir",
               default_value=unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    MEL.connect_material_expressions(sun, "", custom, "SunDir")
    MEL.connect_material_property(custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(m, path)


LABEL_HLSL = """
// Godot's Label3D look: unlit text with a dark outline, from the distance-field font.
// The font is read at full resolution (mip 0): its smaller mips average the distance field into
// grey blocks, which turned small spot-grade labels into faint tinted boxes at a distance. Godot's
// label texture has no mips either. The edge softening is capped so small text keeps its contrast.
float Sdf = Texture2DSampleLevel(Font, FontSampler, UV, 0).r;
float aa = clamp(fwidth(Sdf), 0.004, MaxBlur);
// Small text: the blur range would fatten the strokes until the gaps between them filled in, so
// the fill starts at the glyph edge (0.5) and the dark outline shows around thin strokes, as in Godot.
float fill = smoothstep(0.5 + Thin * aa - aa, 0.5 + Thin * aa + aa, Sdf);
float outer = smoothstep(Edge - aa, Edge + aa, Sdf);
// The text color arrives as raw sRGB vertex color: decode it, then lift it past the exposure.
float3 c = lerp(float3(0, 0, 0), pow(saturate(Tint), 2.2) * Brightness, fill);
return float4(c, outer * lerp(0.85, 1.0, fill));
"""


def make_label(name, on_top):
    """Grading labels (spot grades, finished floors): unlit text with a black outline like Godot's
    Label3D. The on-top one has no depth test, like Godot's no_depth_test floor labels."""
    m, path = fresh_material(name)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    if on_top:
        m.set_editor_property("disable_depth_test", True)
    unreal.load_asset("/Engine/EngineFonts/RobotoDistanceField")   # loads its texture page with it
    page = unreal.find_object(None, "/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField:RobotoDistanceField_PageA")
    font = expr(m, unreal.MaterialExpressionTextureObject, -900, 0, texture=page)
    uv = expr(m, unreal.MaterialExpressionTextureCoordinate, -900, 120)
    vc = vertex_color(m, -900, 200)
    custom = expr(m, unreal.MaterialExpressionCustom, -400, 0, code=LABEL_HLSL,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4, description="Label")
    ins = []
    for n in ("Font", "UV", "Tint", "Edge", "Brightness", "MaxBlur", "Thin"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    MEL.connect_material_expressions(font, "", custom, "Font")
    MEL.connect_material_expressions(uv, "", custom, "UV")
    MEL.connect_material_expressions(scalar(m, "MaxBlur", 0.08, -900, 550), "", custom, "MaxBlur")
    MEL.connect_material_expressions(scalar(m, "Thin", 1.0, -900, 650), "", custom, "Thin")
    MEL.connect_material_expressions(vc, "", custom, "Tint")
    MEL.connect_material_expressions(scalar(m, "Edge", 0.36, -900, 350), "", custom, "Edge")
    MEL.connect_material_expressions(scalar(m, "Brightness", 5.0, -900, 450), "", custom, "Brightness")
    rgb = expr(m, unreal.MaterialExpressionComponentMask, -150, 0, r=True, g=True, b=True, a=False)
    alpha = expr(m, unreal.MaterialExpressionComponentMask, -150, 150, r=False, g=False, b=False, a=True)
    MEL.connect_material_expressions(custom, "", rgb, "")
    MEL.connect_material_expressions(custom, "", alpha, "")
    MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)
    finish(m, path)


def make_overlay():
    """Vertex-colored, see-through, unlit: the footcandle map on the ground."""
    m, path = fresh_material("M_Overlay")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    vc = vertex_color(m, -600, 0)
    # The viewer sets Brightness to undo its exposure, so the key's colors hold by day and night.
    mul = expr(m, unreal.MaterialExpressionMultiply, -300, 0)
    MEL.connect_material_expressions(vc, "", mul, "A")
    MEL.connect_material_expressions(scalar(m, "Brightness", 2.83, -600, 200), "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(vc, "A", unreal.MaterialProperty.MP_OPACITY)
    finish(m, path)


def make_puff():
    """Instanced, unlit, see-through: rain drops, smoke, dust, the funnel and flames. Each instance
    has its color and opacity; Soft fades the edge of a sphere so it reads as a puff."""
    m, path = fresh_material("M_Puff")
    m.set_editor_property("used_with_instanced_static_meshes", True)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    rgb = instance_rgb(m, -1100, -200)
    mul = expr(m, unreal.MaterialExpressionMultiply, -300, -100)
    MEL.connect_material_expressions(rgb, "", mul, "A")
    MEL.connect_material_expressions(scalar(m, "Brightness", 1.0, -600, 50), "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    alpha = expr(m, unreal.MaterialExpressionPerInstanceCustomData, -1100, 250, data_index=3, const_default_value=0.2)
    custom = expr(m, unreal.MaterialExpressionCustom, -500, 250, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="SoftEdge",
                  code="float d = abs(dot(normalize(N), normalize(V))); return saturate(A * lerp(1.0, d * d * d, Soft));")
    ins = []
    for n in ("A", "N", "V", "Soft"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    MEL.connect_material_expressions(alpha, "", custom, "A")
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionVertexNormalWS, -800, 350), "", custom, "N")
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionCameraVectorWS, -800, 450), "", custom, "V")
    MEL.connect_material_expressions(scalar(m, "Soft", 1.0, -800, 550), "", custom, "Soft")
    MEL.connect_material_property(custom, "", unreal.MaterialProperty.MP_OPACITY)
    finish(m, path)


WATER_HLSL = """
// Ripples from wind and rain drops, world space, centimeters.
float2 p = P.xy * 0.02;
float t = T;
float2 g = float2(0, 0);
[loop] for (int i = 0; i < 5; ++i)
{
    float a = 1.1 + i * 2.4;
    float2 d = float2(cos(a), sin(a));
    float f = 1.0 + i * 0.9;
    g += d * cos(dot(p, d) * f + t * (1.5 + i * 0.7)) * 0.35;
}
return normalize(float3(g * Ripple, 1.0));
"""


def make_water():
    """Standing water on the ground: vertex alpha is how solid it looks (deeper is more)."""
    m, path = fresh_material("M_Water")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("tangent_space_normal", False)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    vc = vertex_color(m, -600, 0)
    MEL.connect_material_property(vc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(vc, "A", unreal.MaterialProperty.MP_OPACITY)
    MEL.connect_material_property(scalar(m, "Roughness", 0.06, -300, 200), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(scalar(m, "Specular", 0.8, -300, 300), "", unreal.MaterialProperty.MP_SPECULAR)
    custom = expr(m, unreal.MaterialExpressionCustom, -300, 450, code=WATER_HLSL, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Ripples")
    ins = []
    for n in ("P", "T", "Ripple"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionWorldPosition, -700, 450), "", custom, "P")
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionTime, -700, 550), "", custom, "T")
    MEL.connect_material_expressions(scalar(m, "Ripple", 0.05, -700, 650), "", custom, "Ripple")
    MEL.connect_material_property(custom, "", unreal.MaterialProperty.MP_NORMAL)
    # The sky it mirrors, stronger toward the far edge of the view.
    sky = expr(m, unreal.MaterialExpressionVectorParameter, -700, 800, parameter_name="SkyColor",
               default_value=unreal.LinearColor(0.4, 0.45, 0.5, 0.0))
    glow = expr(m, unreal.MaterialExpressionCustom, -300, 800, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="SkyMirror",
                code="float c = saturate(dot(normalize(V), N)); return Sky.rgb * (0.10 + 0.90 * pow(1.0 - c, 2.5)) * A;")
    ins = []
    for n in ("V", "N", "Sky", "A"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    glow.set_editor_property("inputs", ins)
    MEL.connect_material_expressions(expr(m, unreal.MaterialExpressionCameraVectorWS, -700, 900), "", glow, "V")
    MEL.connect_material_expressions(custom, "", glow, "N")
    MEL.connect_material_expressions(sky, "", glow, "Sky")
    MEL.connect_material_expressions(vc, "A", glow, "A")
    MEL.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(m, path)


def make_lights():
    """The fixtures' light distributions: Config/ies/*.ies (Scripts/make_photometrics.py) as light profiles."""
    import glob, os
    # Interchange crashes importing textures in a command-line run; the plain texture importer does not.
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.Enable 0")
    folder = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Config", "ies")
    for f in sorted(glob.glob(os.path.join(folder, "*.ies"))):
        t = unreal.AssetImportTask()
        for k, v in dict(filename=f, destination_path="/Game/Habersham4D/Lights", destination_name="IES_" + os.path.basename(f)[:-4],
                         replace_existing=True, automated=True, save=True, factory=unreal.TextureFactory()).items():
            t.set_editor_property(k, v)
        AT.import_asset_tasks([t])
        log("light profile " + ", ".join(t.get_editor_property("imported_object_paths")))


def make_map():
    if EAL.does_asset_exist(MAP_PATH):
        log("map already there: " + MAP_PATH)
        return
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH)
    log("saved " + MAP_PATH)


import os
if os.environ.get("ONLY") == "lights":      # just the light profiles, after a change to make_photometrics.py
    make_lights()
elif os.environ.get("ONLY") == "sky":
    make_sky()
else:
    make_element()
    make_glass()
    make_ground()
    make_fixture()
    make_fixture_glass()
    make_sky()
    make_label("M_Label", False)
    make_label("M_LabelOnTop", True)
    make_overlay()
    make_puff()
    make_water()
    make_lights()
    make_map()
log("done")
