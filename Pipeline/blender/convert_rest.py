"""Saves the models that were not rebuilt (doors, windows, lights, gutters, condenser ...) as v2 Blender files, real size, one per model in use.
blender -b -P convert_rest.py"""
import bpy, json, os
P = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')); F = os.path.join(P, 'JobData', 'assets', 'fixtures'); O = os.path.join(P, 'Models_v2', 'Other models'); os.makedirs(O, exist_ok=True)
have = {f[:-9] for _, _, fs in os.walk(os.path.join(P, 'Models_v2')) for f in fs if f.endswith('_v2.blend')}; size = {}
DEF = dict(condensers='condenser', interior_doors='interior_door', door_frames='door_frame', wheel_stops='wheel_stop', electrical_gear='meter_bank')
for e in json.load(open(os.path.join(P, 'JobData', 'data', 'elements.json')))['elements']:
    k = e.get('fixture') or DEF.get(e['category'])
    if k and k not in have: size.setdefault(k, (e['size'], e['category']))
bpy.context.preferences.filepaths.save_version = 0; n = 0
for k, (s, cat) in sorted(size.items()):
    own = k[:3] in ('hf-', 'hg-'); b, _, r = k.partition('__'); f = [x for x in (os.path.join(F, b + '_v2' + ('__' + r if r else '') + '.glb'), os.path.join(F, k + '.glb')) if os.path.exists(x)]
    if k.startswith('hm-') or not f: continue
    bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=f[0])
    for o in bpy.context.scene.objects:
        if o.type == 'MESH': o.scale = (s[0], s[2], s[1]); o.name = cat
        for m in (o.data.materials if o.type == 'MESH' else []):
            if m and m.node_tree and o.data.color_attributes: t = m.node_tree; q = t.nodes.new('ShaderNodeVertexColor'); q.layer_name = o.data.color_attributes[0].name; t.links.new(q.outputs[0], next(x for x in t.nodes if x.type == 'BSDF_PRINCIPLED').inputs['Base Color'])
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(O, (cat + '_' + k[3:9] if own else k) + '_v2.blend'), compress=True); n += 1
print('CONVERTED', n)
