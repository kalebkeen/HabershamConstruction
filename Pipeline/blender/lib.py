"""Helpers for the v2 models. Run inside Blender (background).

Each model is built from real dimensions in inches: x right, y up from the floor, z toward the viewer (front).
save(name, W, H, D) writes Models_v2/<group>/<name>_v2.blend (real size, editable parts, materials, bevel modifiers) and
JobData/assets/fixtures/<name>_v2.glb for the simulator: one mesh in a unit box (the record's size stretches it back),
COLOR_0 = color with glow in alpha, TEXCOORD_0 = (roughness, metallic).
"""
import bpy, bmesh, json, math, os, struct
import numpy as np
P = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
OUT, GLB = os.path.join(P, 'Models_v2'), os.path.join(P, 'JobData', 'assets', 'fixtures')
IN = .0254
# name: (sRGB color, roughness, metallic, glow)
M = dict(white=((.93, .93, .92), .28, 0, 0), porcelain=((.95, .95, .94), .10, 0, 0), acrylic=((.94, .94, .93), .18, 0, 0), steel=((.76, .76, .755), .30, .5, 0), steel_side=((.36, .37, .38), .45, .3, 0),
         chrome=((.84, .85, .86), .12, .65, 0), nickel=((.70, .68, .64), .28, .7, 0), black=((.045, .045, .05), .35, 0, 0), gloss=((.02, .02, .025), .05, 0, 0), darkgrey=((.16, .16, .17), .5, 0, 0),
         grey=((.55, .56, .57), .45, 0, 0), dover=((.93, .925, .90), .42, 0, 0), gap=((.10, .10, .10), .9, 0, 0), rubber=((.07, .07, .07), .85, 0, 0), coil=((.10, .10, .105), .55, .4, 0),
         led=((.25, .95, .45), .5, 0, 1), print=((.75, .76, .78), .5, 0, 0), tank=((.80, .81, .82), .35, 0, 0), copper=((.72, .43, .28), .35, .9, 0), brass=((.74, .60, .32), .35, .9, 0), red=((.65, .10, .08), .5, 0, 0),
         label=((.88, .86, .70), .6, 0, 0), basin=((.70, .70, .70), .33, .5, 0))
_parts = []

def mat(name):
    m = bpy.data.materials.get(name)
    if m: return m
    c, r, me, g = M[name]; m = bpy.data.materials.new(name); lin = [x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4 for x in c]
    try: m.use_nodes = True
    except Exception: pass
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Base Color'].default_value = (*lin, 1); b.inputs['Roughness'].default_value = r; b.inputs['Metallic'].default_value = me
    if g: b.inputs['Emission Color'].default_value = (*lin, 1); b.inputs['Emission Strength'].default_value = 2
    m.diffuse_color = (*lin, 1); return m

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True); _parts.clear()

def obj(name, verts, faces, m, bevel=0, seg=2, smooth=35):
    """verts in model inches."""
    me = bpy.data.meshes.new(name); me.from_pydata([(x * IN, -z * IN, y * IN) for x, y, z in verts], [], [list(map(int, f)) for f in faces])
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); me.materials.append(mat(m))
    me.shade_smooth()
    if smooth: me.set_sharp_from_angle(angle=math.radians(smooth))
    if bevel:
        b = o.modifiers.new('Bevel', 'BEVEL'); b.width = bevel * IN; b.segments = seg; b.limit_method = 'ANGLE'; b.angle_limit = math.radians(40); b.harden_normals = True
    _parts.append(o); return o

def box(x0, y0, z0, x1, y1, z1, m, bevel=.12, seg=2, name='box'):
    v = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    f = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return obj(name, v, f, m, min(bevel, .45 * min(x1 - x0, y1 - y0, z1 - z0)), seg)

def loft(rings, m, name='loft', close=True, cap0=True, cap1=True, bevel=0, smooth=40):
    """rings: lists of equal length of points, joined in order."""
    n = len(rings[0]); v = [p for r in rings for p in r]; f = []
    for k in range(len(rings) - 1):
        for i in range(n if close else n - 1): a, b = k * n + i, k * n + (i + 1) % n; f.append((a, b, b + n, a + n))
    if cap0: f.append(tuple(range(n))[::-1])
    if cap1: f.append(tuple(range(len(v) - n, len(v))))
    return obj(name, v, f, m, bevel, smooth=smooth)

def frame(d):
    d = np.array(d, float); d /= np.linalg.norm(d); a = np.array([0, 1, 0]) if abs(d[1]) < .9 else np.array([1, 0, 0]); u = np.cross(a, d); u /= np.linalg.norm(u); return u, np.cross(d, u)

def tube(pts, r, m, n=12, name='tube', cap=True):
    """A round bar along pts; r: one radius or one per point."""
    pts = np.array(pts, float); R = np.broadcast_to(r, len(pts)); T = np.gradient(pts, axis=0); u, _ = frame(T[0]); rings = []
    for p, t, q in zip(pts, T, R):
        t = t / np.linalg.norm(t); u = u - t * (u @ t); u /= np.linalg.norm(u); w = np.cross(t, u)
        rings.append([tuple(p + q * (math.cos(a) * u + math.sin(a) * w)) for a in np.linspace(0, 2 * math.pi, n, endpoint=False)])
    return loft(rings, m, name, cap0=cap, cap1=cap)

def curve(ctrl, n=8):
    """Catmull-Rom through the control points."""
    c = np.array(ctrl, float); c = np.vstack([2 * c[0] - c[1], c, 2 * c[-1] - c[-2]]); o = []
    for a, b, d, e in zip(c, c[1:], c[2:], c[3:]):
        for t in np.linspace(0, 1, n, endpoint=False): o.append(.5 * (2 * b + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t * t + (3 * b - a - 3 * d + e) * t ** 3))
    return np.array(o + [c[-2]])

def cyl(p, q, r, m, n=20, r2=None, bevel=0, name='cyl'):
    p, q = np.array(p, float), np.array(q, float); u, w = frame(q - p); a = np.linspace(0, 2 * math.pi, n, endpoint=False)
    return loft([[tuple(c + s * (math.cos(t) * u + math.sin(t) * w)) for t in a] for c, s in ((p, r), (q, r if r2 is None else r2))], m, name, bevel=bevel)

def lathe(prof, c, m, n=24, axis='y', name='lathe', cap0=True, cap1=True):
    """prof: (radius, along the axis)."""
    R = []
    for r, h in prof:
        a = np.linspace(0, 2 * math.pi, n, endpoint=False)
        R.append([{'y': (c[0] + r * math.cos(t), c[1] + h, c[2] + r * math.sin(t)), 'z': (c[0] + r * math.cos(t), c[1] + r * math.sin(t), c[2] + h), 'x': (c[0] + h, c[1] + r * math.cos(t), c[2] + r * math.sin(t))}[axis] for t in a])
    return loft(R, m, name, cap0=cap0, cap1=cap1)

def sup(cx, y, cz, a, b, e=2.5, n=32, bf=None):
    """Superellipse ring at height y; bf: another half depth toward the front (egg shape)."""
    o = []
    for t in np.linspace(0, 2 * math.pi, n, endpoint=False):
        c, s = math.cos(t), math.sin(t); d = bf if bf and s > 0 else b
        o.append((cx + a * math.copysign(abs(c) ** (2 / e), c), y, cz + d * math.copysign(abs(s) ** (2 / e), s)))
    return o

def mirror_x():
    for o in _parts:
        for v in o.data.vertices: v.co.x = -v.co.x
        o.data.flip_normals()

def arrays():
    """All parts as drawn: positions (model inches), normals, colors, (rough, metal)."""
    dg = bpy.context.evaluated_depsgraph_get(); out = [[], [], [], []]
    for o in _parts:
        e = o.evaluated_get(dg); me = e.to_mesh(); me.calc_loop_triangles(); n = len(me.loop_triangles)
        if not n: continue
        L = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('loops', L); V = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('vertices', V)
        co = np.empty(len(me.vertices) * 3); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3)[V]
        nr = np.empty(len(me.loops) * 3); me.corner_normals.foreach_get('vector', nr); nr = nr.reshape(-1, 3)[L]
        mw = np.array(o.matrix_world); co = co @ mw[:3, :3].T + mw[:3, 3]; nr = nr @ mw[:3, :3].T
        c, r, mt, g = M[o.data.materials[0].name.split('.')[0]]; col = np.tile([*c, g], (n * 3, 1)).astype(float)
        at = me.color_attributes.get('Col')
        if at:
            q = np.empty(len(at.data) * 4); at.data.foreach_get('color', q); q = q.reshape(-1, 4)[V if at.domain == 'POINT' else L]; col[:, :3] = q[:, :3]
        out[0].append(np.stack([co[:, 0], co[:, 2], -co[:, 1]], 1) / IN); out[1].append(np.stack([nr[:, 0], nr[:, 2], -nr[:, 1]], 1)); out[2].append(col); out[3].append(np.tile([r, mt], (n * 3, 1)))
        e.to_mesh_clear()
    return [np.vstack(a) for a in out]

def write_glb(path, pos, nrm, col, rm):
    """Vertices that are the same are shared."""
    k = np.hstack([np.round(pos, 5), np.round(nrm, 3), np.round(col, 3), np.round(rm, 2)]); _, i, inv = np.unique(k, axis=0, return_index=True, return_inverse=True); inv = inv.ravel()
    buf = b''; views = []; acc = []
    def add(a, ct, t, target, **kw):
        nonlocal buf
        b = a.tobytes(); views.append(dict(buffer=0, byteOffset=len(buf), byteLength=len(b), target=target)); buf += b + b'\0' * (-len(b) % 4); acc.append(dict(bufferView=len(views) - 1, componentType=ct, count=len(a), type=t, **kw))
    p = pos[i].astype('<f4'); add(p, 5126, 'VEC3', 34962, min=p.min(0).tolist(), max=p.max(0).tolist()); add(nrm[i].astype('<f4'), 5126, 'VEC3', 34962)
    add(np.round(np.clip(col[i], 0, 1) * 65535).astype('<u2'), 5123, 'VEC4', 34962, normalized=True); add(rm[i].astype('<f4'), 5126, 'VEC2', 34962); add(inv.astype('<u4'), 5125, 'SCALAR', 34963)
    js = json.dumps(dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])], nodes=[dict(mesh=0)], meshes=[dict(primitives=[dict(attributes=dict(POSITION=0, NORMAL=1, COLOR_0=2, TEXCOORD_0=3), indices=4)])],
                         buffers=[dict(byteLength=len(buf))], bufferViews=views, accessors=acc)).encode(); js += b' ' * (-len(js) % 4)
    with open(path, 'wb') as f: f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(buf)) + struct.pack('<I4s', len(js), b'JSON') + js + struct.pack('<I4s', len(buf), b'BIN\0') + buf)
    return len(inv) // 3, len(i)

def save(name, W, H, D, group, note=''):
    """W, H, D: the record's box in inches; the model may stand a little outside it."""
    bpy.context.view_layer.update(); p, n, c, r = arrays(); s = np.array([W, H, D], float)
    q = p / s - [0, .5, 0]; m = n * s; m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)
    t, v = write_glb(os.path.join(GLB, name + '_v2.glb'), q, m, c, r)
    bpy.context.scene['source'] = note; bpy.context.scene.unit_settings.system = 'IMPERIAL'; os.makedirs(os.path.join(OUT, group), exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0; bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, group, name + '_v2.blend'), compress=True)
    print(f'MODEL {name}: {t} triangles, {v} vertices, extents {np.round(p.min(0), 1).tolist()} {np.round(p.max(0), 1).tolist()}')
