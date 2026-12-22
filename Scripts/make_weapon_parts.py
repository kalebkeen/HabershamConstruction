# The parts of the Weapons FREE pack's guns that move when they are reloaded, cut out of its models, and the rounds that go in.
# Run by make_weapon_parts.bat in Unreal's Python with the Geometry Script plugin on. They land in Content/Weapons_Free/Habersham,
# which stays out of the repository like the pack they are made from.
import math
import unreal

PACK, OUT = "/Game/Weapons_Free/Meshes/", "/Game/Weapons_Free/Habersham/"
Assets, Edits, Split = unreal.GeometryScript_AssetUtils, unreal.GeometryScript_MeshEdits, unreal.GeometryScript_MeshDecomposition
Shapes, Ask, Move, UV = unreal.GeometryScript_Primitives, unreal.GeometryScript_MeshQueries, unreal.GeometryScript_MeshTransforms, unreal.GeometryScript_UVs
MATERIAL = unreal.load_asset("/Game/Weapons_Free/Materials/M_Material")
# Places in the pack's palette.
BRASS, RED, COPPER, BLACK = (0.5996, 0.9590), (0.0098, 0.4551), (0.7988, 0.7168), (0.8730, 0.9785)


def pieces(name):
    """The model's separate pieces, each with its bounds."""
    mesh = unreal.DynamicMesh()
    lod = unreal.GeometryScriptMeshReadLOD()
    mesh, _ = Assets.copy_mesh_from_static_mesh_v2(unreal.load_asset(PACK + name), mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(), lod)
    pool = unreal.DynamicMeshPool()
    _, parts = Split.split_mesh_by_components(mesh, pool)
    return [(p, Ask.get_mesh_bounding_box(p)) for p in parts]


def joined(parts, shift=unreal.Vector(0, 0, 0)):
    out = unreal.DynamicMesh()
    for p in parts:
        Edits.append_mesh(out, p, unreal.Transform(location=shift))
    return out


def save(mesh, name):
    path = OUT + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    asset, result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, o)
    asset.set_material(0, MATERIAL)
    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    unreal.log_warning(f"PART {name} {mesh.get_triangle_count()} triangles, {result}")


def inside(b, x, y=None, z=None):
    e = 0.15
    for v, lo, hi in ((x, b.min.x, b.max.x), (y, b.min.y, b.max.y), (z, b.min.z, b.max.z)):
        if v and (lo < v[0] - e or hi > v[1] + e):
            return False
    return True


def rod(mesh, at, radius, length, paint, along_x=True, steps=12, top=None):
    """A round bar from at, along x, in one color of the palette."""
    one = unreal.DynamicMesh()
    turn = unreal.Rotator(pitch=-90, yaw=0, roll=0) if along_x else unreal.Rotator()
    o = unreal.GeometryScriptPrimitiveOptions()
    if top is None:
        Shapes.append_cylinder(one, o, unreal.Transform(location=at, rotation=turn), radius, length, steps)
    else:
        Shapes.append_cone(one, o, unreal.Transform(location=at, rotation=turn), radius, top, length, steps, 2)
    UV.scale_mesh_u_vs(one, 0, unreal.Vector2D(0.003, 0.003), unreal.Vector2D(0.0, 0.0), unreal.GeometryScriptMeshSelection())
    UV.translate_mesh_u_vs(one, 0, unreal.Vector2D(*paint), unreal.GeometryScriptMeshSelection())
    Edits.append_mesh(mesh, one, unreal.Transform())


# The bolt: the knob, its stalk and the round back end it turns with.
P = pieces("SM_sniper_rifle_001")
bolt = [p for p, b in P if inside(b, (6.8, 12.6), (6.8, 13.4)) or inside(b, (8.7, 10.7), (-0.5, 12.4)) or inside(b, (4.0, 13.4), (-1.6, 1.6), (10.8, 13.5))]
assert len(bolt) == 3, len(bolt)
save(joined(bolt), "SM_sniper_bolt")
save(joined([p for p, _ in P if p not in bolt]), "SM_sniper_body")
# One of the rounds in the loops on its stock, lying along x with the tip ahead.
one = [p for p, b in P if inside(b, (-42.2, -39.0), (3.0, 6.8))]
assert len(one) == 3, len(one)
round_ = unreal.DynamicMesh()
rod(round_, unreal.Vector(-6, 0, 0), 0.95, 7.6, BRASS)
rod(round_, unreal.Vector(1.6, 0, 0), 0.62, 1.4, BRASS)
rod(round_, unreal.Vector(3.0, 0, 0), 0.55, 3.0, COPPER, top=0.08)
save(round_, "SM_round")

# The rifle's charging handle.
P = pieces("SM_rifle_001")
handle = [p for p, b in P if inside(b, (9.6, 24.9), (0.8, 7.4), (20.2, 25.8)) or inside(b, (6.6, 9.6), (3.0, 5.3), (22.8, 25.3)) or inside(b, (5.5, 10.5), (0.8, 4.5), (21.2, 26.7))]
assert len(handle) == 3, len(handle)
save(joined(handle), "SM_rifle_handle")
save(joined([p for p, _ in P if p not in handle]), "SM_rifle_body")

# A 12 gauge shell, brass end behind.
shell = unreal.DynamicMesh()
rod(shell, unreal.Vector(-6.0, 0, 0), 1.95, 0.4, BRASS)
rod(shell, unreal.Vector(-5.6, 0, 0), 1.75, 2.2, BRASS)
rod(shell, unreal.Vector(-3.4, 0, 0), 1.7, 9.0, RED)
save(shell, "SM_shell")

# Six empty cases as they sit in the drum, and the loader with six rounds that replaces them. The rims are flush with its back.
cases, loader = unreal.DynamicMesh(), unreal.DynamicMesh()
for k in range(6):
    a = math.radians(30 + 60 * k)
    y, z = 2.75 * math.cos(a), 2.75 * math.sin(a)
    for m in (cases, loader):
        rod(m, unreal.Vector(-4.2, y, z), 1.12, 0.35, BRASS)
        rod(m, unreal.Vector(-3.85, y, z), 0.95, 5.6, BRASS)
    rod(loader, unreal.Vector(1.75, y, z), 0.9, 2.2, COPPER, top=0.35)
rod(loader, unreal.Vector(-5.9, 0, 0), 4.0, 1.7, BLACK)
rod(loader, unreal.Vector(-8.4, 0, 0), 1.7, 2.5, BLACK)
save(cases, "SM_cases")
save(loader, "SM_loader")
