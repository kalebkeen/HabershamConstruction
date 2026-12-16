"""One picture of many v2 models. blender -b -P sheet.py -- <out.png> <columns> <pitch m> <camera tilt deg> <blend ...>"""
import bpy, sys, math, os
from mathutils import Vector
a = sys.argv[sys.argv.index('--') + 1:]; out, cols, pitch, tilt, files = a[0], int(a[1]), float(a[2]), float(a[3]), a[4:]
bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene; rows = math.ceil(len(files) / cols)
for k, f in enumerate(files):
    with bpy.data.libraries.load(os.path.abspath(f)) as (s, d): d.objects = list(s.objects)
    ob = [o for o in d.objects if o]
    off = Vector(((k % cols) * pitch, (k // cols) * -pitch * 1.25, 0)); r = math.radians(-25)
    for o in ob:
        S.collection.objects.link(o)
        if o.parent is None:
            x, y, z = o.location; o.location = (x * math.cos(r) - y * math.sin(r) + off.x, x * math.sin(r) + y * math.cos(r) + off.y, z); o.rotation_euler.z += r
bpy.ops.mesh.primitive_plane_add(size=500); m = bpy.data.materials.new('floor'); m.use_nodes = True; n = next(x for x in m.node_tree.nodes if x.type == 'BSDF_PRINCIPLED'); n.inputs['Base Color'].default_value = (.35, .36, .38, 1); n.inputs['Roughness'].default_value = .8; bpy.context.object.data.materials.append(m)
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.75, .82, .95, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .7
l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy = 3; l.data.angle = .05; l.rotation_euler = (math.radians(45), 0, math.radians(35)); S.collection.objects.link(l)
W, H = cols * pitch, rows * pitch * 1.25; c = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); c.data.type = 'ORTHO'; S.collection.objects.link(c); S.camera = c
t = math.radians(tilt); hh = H * math.sin(t) + pitch * 1.1 * math.cos(t); c.data.ortho_scale = max(W, hh * W / hh) * 1.03; c.rotation_euler = (math.pi / 2 - t, 0, 0)
mid = Vector((W / 2 - pitch / 2, -H / 2 + pitch * .62, pitch * .42)); c.location = mid + Vector((0, -math.cos(t), math.sin(t))) * 100; c.data.clip_end = 400
S.render.resolution_x = 1500; S.render.resolution_y = int(1500 * hh / W); S.render.filepath = out; S.view_settings.view_transform = 'Standard'
try: S.render.engine = 'BLENDER_EEVEE'
except Exception: S.render.engine = 'BLENDER_EEVEE_NEXT'
bpy.ops.render.render(write_still=True)
