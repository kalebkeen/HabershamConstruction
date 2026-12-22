"""Blood and gore for zombie mode, all our own. Run Scripts\\make_gore.bat with the simulator closed.
First, in plain Python (numpy, Pillow), it paints Textures_v2/gore/T_Blood.png: four splats side by side, two by two. The brightness is
how thick the blood lies. Then, in Unreal's Python, it makes T_Blood, M_Blood (splats on floors and walls; custom data: which splat,
how far it has spread, how dark), M_Gore (wet flesh, and bone where U is above 2), SM_Stump and SM_Chunk.
"""
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PNG = os.path.join(ROOT, "Textures_v2", "gore", "T_Blood.png")


def paint():
    import numpy as np
    from PIL import Image, ImageFilter
    N, rng = 512, np.random.default_rng(4)
    y, x = np.mgrid[0:N, 0:N] / N - 0.5

    def blob(cx, cy, r, wob=0.0, seed=0, sx=1.0, turn=0.0):
        c, s = math.cos(turn), math.sin(turn)
        u, v = (x - cx) * c + (y - cy) * s, -(x - cx) * s + (y - cy) * c
        a, d = np.arctan2(v, u / sx), np.hypot(u / sx, v)
        q = np.random.default_rng(seed)
        edge = 1.0 + wob * sum(q.uniform(0.3, 1.0) / k * np.sin(k * a + q.uniform(0, 6.3)) for k in range(2, 10))
        return np.clip(1.0 - d / (r * edge), 0, 1)

    out = []
    # 0: a pool, spreading: thick in the middle all the way out.
    out.append(np.clip(blob(0, 0, 0.44, 0.10, 1) * 1.0 + 0.0, 0, 1) ** 0.8)
    # 1: a splat with drops thrown out all round.
    m = blob(0, 0, 0.20, 0.30, 2) ** 0.6
    for _ in range(80):
        a, d = rng.uniform(0, 6.283), rng.uniform(0.14, 0.45)
        m = np.maximum(m, blob(d * math.cos(a), d * math.sin(a), rng.uniform(0.006, 0.030) * (0.6 / (0.4 + d * 2)), 0.1, int(rng.integers(999)), rng.uniform(1.0, 3.2), a) ** 0.5)
    out.append(m)
    # 2: spray, all one way (+x).
    m = blob(-0.30, 0, 0.12, 0.28, 3, 1.3) ** 0.6
    for _ in range(130):
        d, a = rng.uniform(0.0, 0.76), rng.normal(0, 0.24)
        m = np.maximum(m, blob(-0.33 + d * math.cos(a), d * math.sin(a), rng.uniform(0.005, 0.022), 0.1, int(rng.integers(999)), rng.uniform(1.5, 4.5), a) ** 0.5)
    out.append(m)
    # 3: a wall: a splat that runs down (+y).
    m = blob(0, -0.24, 0.17, 0.30, 5) ** 0.6
    for _ in range(9):
        cx, w, n = rng.uniform(-0.14, 0.14), rng.uniform(0.007, 0.014), rng.uniform(0.15, 0.62)
        run = np.clip(1 - np.abs(x - cx - 0.004 * np.sin(y * 40 + cx * 90)) / w, 0, 1) * (y > -0.27) * (y < -0.27 + n)
        m = np.maximum(m, np.maximum(run ** 0.6, blob(cx, -0.27 + n, w * 1.35, 0, 1) ** 0.5))
    for _ in range(40):
        a, d = rng.uniform(0, 6.283), rng.uniform(0.12, 0.24)
        m = np.maximum(m, blob(d * math.cos(a), -0.24 + d * math.sin(a), rng.uniform(0.004, 0.014), 0.1, 7) ** 0.5)
    out.append(m)
    sheet = np.vstack([np.hstack(out[:2]), np.hstack(out[2:])])
    os.makedirs(os.path.dirname(PNG), exist_ok=True)
    Image.fromarray((sheet * 255).astype("uint8")).filter(ImageFilter.GaussianBlur(0.8)).save(PNG)
    print("painted", PNG)


def build():
    import unreal
    MEL, EAL, AT, MP = unreal.MaterialEditingLibrary, unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools(), unreal.MaterialProperty
    TEX, MAT, MESH = "/Game/Habersham4D/Textures", "/Game/Habersham4D/Materials", "/Game/Habersham4D/Meshes"
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.PNG 0")
    t = unreal.AssetImportTask()
    for k, v in dict(filename=PNG, destination_path=TEX, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items():
        t.set_editor_property(k, v)
    AT.import_asset_tasks([t])
    tex = EAL.load_asset(TEX + "/T_Blood")
    tex.set_editor_property("srgb", False)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
    EAL.save_loaded_asset(tex, False)

    def material(name):
        if EAL.does_asset_exist(MAT + "/" + name):
            EAL.delete_asset(MAT + "/" + name)
        return AT.create_asset(name, MAT, unreal.Material, unreal.MaterialFactoryNew())

    def node(m, kind, x, y, **props):
        e = MEL.create_material_expression(m, kind, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def custom(m, code, kind, inputs):
        c = node(m, unreal.MaterialExpressionCustom, -300, 0, code=code, output_type=kind)
        slots = []
        for n, _ in inputs:
            s = unreal.CustomInput()
            s.set_editor_property("input_name", n)
            slots.append(s)
        c.set_editor_property("inputs", slots)
        for n, (e, pin) in inputs:
            assert MEL.connect_material_expressions(e, pin, c, n), n
        return c

    F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
    m = material("M_Blood")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property("opacity_mask_clip_value", 0.5)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    d = [node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 150 * (k + 1), data_index=k, const_default_value=v) for k, v in enumerate((0.0, 1.0, 0.0))]
    at = custom(m, "float c=floor(D+0.5); return float3((clamp(UV,0.004,0.996)+float2(fmod(c,2),floor(c/2)))*0.5,0);", F3, [("UV", (uv, "")), ("D", (d[0], ""))])
    xy = node(m, unreal.MaterialExpressionComponentMask, -600, 0, r=True, g=True, b=False, a=False)
    MEL.connect_material_expressions(at, "", xy, "")
    s = node(m, unreal.MaterialExpressionTextureSample, -500, 0, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    MEL.connect_material_expressions(xy, "", s, "UVs")
    # Spreading: at first only the thickest part shows.
    MEL.connect_material_property(custom(m, "return saturate((T-lerp(0.98,0.10,saturate(G)))*14.0+0.5);", F1, [("T", (s, "R")), ("G", (d[1], ""))]), "", MP.MP_OPACITY_MASK)
    MEL.connect_material_property(custom(m, "return lerp(float3(0.17,0.004,0.003),float3(0.040,0.0012,0.0012),saturate(T*1.6))*lerp(1.0,0.45,saturate(D));", F3, [("T", (s, "R")), ("D", (d[2], ""))]), "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(custom(m, "return lerp(0.62,0.40,saturate(T*2.0));", F1, [("T", (s, "R"))]), "", MP.MP_ROUGHNESS)
    MEL.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m, False)

    m = material("M_Gore")
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    s = node(m, unreal.MaterialExpressionTextureSample, -500, 0, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    MEL.connect_material_expressions(uv, "", s, "UVs")
    MEL.connect_material_property(custom(m, "float3 meat=lerp(float3(0.075,0.004,0.004),float3(0.26,0.030,0.022),saturate(T)); return UV.x>2.0?lerp(float3(0.52,0.42,0.30),float3(0.20,0.02,0.015),saturate(T*0.7)):meat;", F3, [("T", (s, "R")), ("UV", (uv, ""))]), "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(custom(m, "return lerp(0.16,0.42,saturate(T));", F1, [("T", (s, "R"))]), "", MP.MP_ROUGHNESS)
    MEL.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m, False)
    gore = m

    Edits, Shapes, Ask, UV = unreal.GeometryScript_MeshEdits, unreal.GeometryScript_Primitives, unreal.GeometryScript_MeshQueries, unreal.GeometryScript_UVs
    O = unreal.GeometryScriptPrimitiveOptions()

    def lump(size, rough, seed, rings=7, around=11):
        g = unreal.DynamicMesh()
        Shapes.append_sphere_lat_long(g, O, unreal.Transform(), 1.0, rings, around)
        rnd = random.Random(seed)
        waves = [(unreal.Vector(rnd.uniform(-4, 4), rnd.uniform(-4, 4), rnd.uniform(-4, 4)), rnd.uniform(0, 6.3)) for _ in range(6)]
        for k in range(Ask.get_num_vertex_i_ds(g)):
            p, _ = Ask.get_vertex_position(g, k)
            r = 1.0 + rough * sum(math.sin(p.x * w.x + p.y * w.y + p.z * w.z + f) for w, f in waves) / 3.0
            Edits.set_vertex_position(g, k, unreal.Vector(p.x * size[0] * r, p.y * size[1] * r, p.z * size[2] * r))
        unreal.GeometryScript_Normals.recompute_normals(g, unreal.GeometryScriptCalculateNormalsOptions())
        return g

    def save(g, name):
        path = MESH + "/" + name
        if EAL.does_asset_exist(path):
            EAL.delete_asset(path)
        a, how = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(g, path, unreal.GeometryScriptCreateNewStaticMeshAssetOptions())
        a.set_material(0, gore)
        EAL.save_loaded_asset(a, False)
        unreal.log_warning(f"GORE {name} {g.get_triangle_count()} triangles")

    # A torn end 10 cm across, sticking out along +x, with the bone in the middle.
    g = lump((2.6, 5.0, 5.0), 0.30, 3, 8, 14)
    for k in range(7):
        a = k * 0.9
        Edits.append_mesh(g, lump((1.6, 1.5, 1.2), 0.35, 20 + k, 5, 7), unreal.Transform(location=unreal.Vector(1.7, 3.1 * math.cos(a), 3.1 * math.sin(a))))
    bone = unreal.DynamicMesh()
    Shapes.append_cylinder(bone, O, unreal.Transform(location=unreal.Vector(0, 0, 0), rotation=unreal.Rotator(pitch=-90, yaw=0, roll=0)), 1.25, 5.2, 9)
    UV.translate_mesh_u_vs(bone, 0, unreal.Vector2D(5.0, 0.0), unreal.GeometryScriptMeshSelection())
    Edits.append_mesh(g, bone, unreal.Transform())
    save(g, "SM_Stump")
    save(lump((1.0, 0.7, 0.55), 0.45, 9, 6, 8), "SM_Chunk")


try:
    import unreal  # noqa: F401
    build()
except ImportError:
    paint()
