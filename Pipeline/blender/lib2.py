"""Helpers for the fine-detail models (doors, windows, lights, condensers, mailboxes), on top of lib.py.

Models are built in inches like lib.py: x along the wall (or across the fixture), y up, z toward the viewer
(outdoors for windows and doors, away from the wall for wall lights). Two ways out:

  save(...)        lib.py's way: a named model in a unit box, the record's size stretches it back.
  save_fit(...)    a model that replaces one of the shapes taken from the architect's model or drawn by the
                   pipeline (hg-/hf- names). It is built around that record's center in real inches and mapped
                   onto the record's own axes, so it lands exactly where the old shape stood.

Glass models (kind 'glass', the hg- shapes and patio doors): vertex alpha is the opacity (M_FixtureGlass).
Everything else: vertex alpha is the glow (M_FixtureV2), as in lib.py.
"""
import os, sys, json, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
from lib import _parts
import lib
import numpy as np

# Finishes. Colors are sRGB screen values of the products and paints named in the notes of each model.
M.update(
    vinyl=((.95, .95, .935), .32, 0, 0),           # Andersen 200 Series white
    trim_ext=((.953, .941, .902), .55, 0, 0),      # SW Charleston White, satin
    trim_int=((.929, .918, .878), .45, 0, 0),      # SW 7008 Alabaster, semi-gloss
    liner=((.80, .80, .78), .40, 0, 0),            # jamb liner
    shadow=((.30, .30, .29), .60, 0, 0),           # SDL spacer (shadow) bar
    glass=((.32, .40, .43), .05, 0, 0),            # Low-E glass, its opacity in OPAC
    screen=((.10, .10, .10), .80, 0, 0),           # screen cloth, its opacity in OPAC
    sframe=((.93, .93, .92), .45, .2, 0),          # screen frame
    satin=((.71, .70, .67), .28, .75, 0),          # satin nickel hardware
    alum=((.78, .78, .76), .35, .7, 0),            # mill aluminum threshold
    bronze=((.24, .20, .16), .45, .5, 0),          # bronze (wall packs)
    mblack=((.05, .05, .055), .55, 0, 0),          # matte black
    mwhite=((.92, .92, .91), .55, 0, 0),           # matte white metal
    bnickel=((.66, .65, .62), .30, .8, 0),         # brushed nickel
    clear=((.85, .88, .88), .05, 0, 0),            # clear glass shade (lights): drawn as a pale shell
    lens=((.96, .95, .93), .30, 0, 0),             # frosted lens, glows with the lamp
    lamp=((1.0, .93, .80), .30, 0, 1),             # lit lamp
    diffuser=((1.0, .96, .88), .40, 0, 1),         # lit LED diffuser
    goodman=((.77, .77, .74), .45, .15, 0),        # Goodman cabinet, architectural grey
    guard=((.20, .21, .21), .55, .3, 0),           # coil guard louvers
    fin=((.55, .56, .55), .45, .6, 0),             # coil fins
    sand=((.80, .74, .62), .55, .1, 0),            # Salsbury sandstone powder coat
    keyhole=((.25, .24, .22), .40, .6, 0),
    numplate=((.95, .95, .92), .50, 0, 0),
    concrete=((.70, .70, .68), .85, 0, 0),
    wood=((.62, .48, .32), .70, 0, 0),
    pvc=((.92, .92, .91), .50, 0, 0),
    steel_d=((.40, .41, .42), .45, .6, 0),
    copper_d=((.60, .38, .26), .40, .8, 0),
    insul=((.08, .08, .08), .80, 0, 0),
)
OPAC = {'glass': .30, 'screen': .55, 'clear': .45}


def color(name, rgb, rough=.5, metal=0, glow=0):
    """A material of its own (door colors per building)."""
    M[name] = (tuple(rgb), rough, metal, glow); return name


def hexrgb(h): return tuple(int(h[i:i + 2], 16) / 255 for i in (1, 3, 5))


def bevel_box(x0, y0, z0, x1, y1, z1, m, b=.06, name='box', seg=1): return box(x0, y0, z0, x1, y1, z1, m, b, seg, name)


def prism_xy(pts, z0, z1, m, name='prism', bevel=0):
    """A profile in x,y (counter-clockwise) pushed from z0 to z1."""
    return loft([[(x, y, z0) for x, y in pts], [(x, y, z1) for x, y in pts]], m, name, bevel=bevel, smooth=30)


def prism_yz(pts, x0, x1, m, name='prism', bevel=0):
    """A profile in (y, z) pushed along x from x0 to x1."""
    return loft([[(x0, y, z) for y, z in pts], [(x1, y, z) for y, z in pts]], m, name, bevel=bevel, smooth=30)


def prism_zx(pts, y0, y1, m, name='prism', bevel=0):
    """A profile in (z, x) pushed up from y0 to y1."""
    return loft([[(x, y0, z) for z, x in pts], [(x, y1, z) for z, x in pts]], m, name, bevel=bevel, smooth=30)


def _arrays_with_alpha(glass):
    p, n, c, r = arrays()
    if glass:
        # alpha: opacity. lib.arrays put the glow there; glass models have no glow, so mark the see-through parts.
        a = np.ones(len(c))
        names = []
        dg = bpy.context.evaluated_depsgraph_get()
        for o in _parts:
            e = o.evaluated_get(dg); me = e.to_mesh(); me.calc_loop_triangles(); k = len(me.loop_triangles) * 3; e.to_mesh_clear()
            if k: names.append((o.data.materials[0].name.split('.')[0], k))
        i = 0
        for nm, k in names:
            if nm in OPAC: a[i:i + k] = OPAC[nm]
            i += k
        c = c.copy(); c[:, 3] = a
    return p, n, c, r


_saved = set()


def _blend(group, name, note):
    """Saves the editable .blend; models that differ only in size share one file (the first one made)."""
    if name in _saved: return
    _saved.add(name)
    for o in _parts:      # see-through materials in the .blend too
        m = o.data.materials[0]
        if m.name.split('.')[0] in OPAC:
            b = next(x for x in m.node_tree.nodes if x.type == 'BSDF_PRINCIPLED'); b.inputs['Alpha'].default_value = OPAC[m.name.split('.')[0]]
            try: m.surface_render_method = 'BLENDED'
            except Exception: pass
    bpy.context.scene['source'] = note; bpy.context.scene.unit_settings.system = 'IMPERIAL'; os.makedirs(os.path.join(lib.OUT, group), exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0; bpy.ops.wm.save_as_mainfile(filepath=os.path.join(lib.OUT, group, name + '_v2.blend'), compress=True)


def save(name, W, H, D, group, note='', glass=False, blend_name=None):
    """lib.save with the glass option: the model stands on y = 0, centered in x and z."""
    bpy.context.view_layer.update(); p, n, c, r = _arrays_with_alpha(glass); s = np.array([W, H, D], float)
    q = p / s - [0, .5, 0]; m = n * s; m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)
    t, v = write_glb(os.path.join(lib.GLB, v2_name(name) + '.glb'), q, m, c, r)
    _blend(group, blend_name or name, note)
    print(f'MODEL {name}: {t} triangles, {v} vertices, extents {np.round(p.min(0), 1).tolist()} {np.round(p.max(0), 1).tolist()}')
    return t


def v2_name(n):
    """The viewer's name for a version 2 model: roof_shingles__black -> roof_shingles_v2__black."""
    b, _, r = n.partition('__'); return b + '_v2' + ('__' + r if r else '')


def frame_of(size, thin, out):
    """Maps model inches (x along the wall, y up, z outward) onto a record's glb axes (meters).
    thin: the record's axis through the wall, 'x' or 'z'; out: +1 or -1, its outward sign."""
    if thin == 'z': R = np.array([[out, 0, 0], [0, 1, 0], [0, 0, out]], float)        # rotate 180 about y when out is -1
    else: R = np.array([[0, 0, out], [0, 1, 0], [-out, 0, 0]], float)                   # x' = out*z, z' = -out*x
    return R


def save_fit(glb_name, size, thin, out, group, note='', glass=False, blend_name=None):
    """Writes <glb_name>_v2.glb for a record of this size (meters), its center at the model's origin."""
    bpy.context.view_layer.update(); p, n, c, r = _arrays_with_alpha(glass)
    R = frame_of(size, thin, out); s = np.array(size, float)
    P = (p * IN) @ R.T; N = n @ R.T
    q = P / s; m = N * s; m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)
    t, v = write_glb(os.path.join(lib.GLB, v2_name(glb_name) + '.glb'), q, m, c, r)
    if '__' in glb_name:      # a new variant name: the same model under its plain name for -assets-v1
        import shutil; shutil.copyfile(os.path.join(lib.GLB, v2_name(glb_name) + '.glb'), os.path.join(lib.GLB, glb_name + '.glb'))
    _blend(group, blend_name or glb_name, note)
    print(f'MODEL {glb_name}: {t} triangles, {v} vertices, size {np.round(s, 3).tolist()}, fills {np.round(q.min(0), 2).tolist()} {np.round(q.max(0), 2).tolist()}')
    return t


def elements():
    return json.load(open(os.path.join(lib.P, 'JobData', 'data', 'elements.json')))['elements']


def old_parts(fixture, size):
    """The old shape's triangles by color, in record meters: {rgb rounded: (n,3) points}."""
    import struct
    b = open(os.path.join(lib.GLB, fixture + '.glb'), 'rb').read(); jl = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + jl]); B = b[20 + jl + 8:]
    pr = j['meshes'][0]['primitives'][0]; A, V = j['accessors'], j['bufferViews']
    def acc(i):
        a = A[i]; v = V[a['bufferView']]; k = {'VEC3': 3, 'VEC4': 4, 'VEC2': 2}[a['type']]
        dt = {5126: '<f4', 5123: '<u2'}[a['componentType']]; x = np.frombuffer(B, dt, a['count'] * k, v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, k).astype(float)
        return x / 65535 if a['componentType'] == 5123 else x
    P = acc(pr['attributes']['POSITION']) * np.array(size); C = acc(pr['attributes']['COLOR_0'])
    out = {}
    for key in {tuple(np.round(c[:3], 2)) for c in C}:
        out[key] = P[np.all(np.abs(np.round(C[:, :3], 2) - key) < 1e-6, 1)]
    return out, P, C


def bounds():
    """Extents of the model so far, model inches: (min xyz, max xyz)."""
    bpy.context.view_layer.update(); p = arrays()[0]; return p.min(0), p.max(0)


def shift(dx=0, dy=0, dz=0):
    """Moves every part by model inches (x along, y up, z out)."""
    for o in _parts: o.location.x += dx * IN; o.location.y -= dz * IN; o.location.z += dy * IN
