"""The plants of sheets L100, L101 and L200, by species, at the size the planting schedule gives.
blender -b -P plants.py [-- code ...]
Leaf shape, size, habit and flower of each species are modeled; every leaf is geometry, so no cut-out pictures are needed.
Units: inches. The plant box (W, H) is the size of the record in the simulator.
"""
import sys, os, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lib
from lib import *
import bpy
M.update(leaf=((.3, .4, .2), .45, 0, .55), bark=((.35, .28, .22), .95, 0, 0), flower=((.9, .5, .6), .6, 0, .7))
R = np.random.default_rng(1); UP = np.array([0., 1, 0])
nrm = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

class Soup:
    """Triangles with a color and a soft normal for each corner."""
    def __init__(s): s.p, s.n, s.c = [], [], []
    def add(s, tri, col, out=None, soft=.6):
        """tri (k, 3, 3); col (k, 3); out: directions away from the plant's middle."""
        n = nrm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]))
        if out is not None: o = nrm(out); n = n * np.where((n * o).sum(1, keepdims=True) < 0, -1, 1); n = nrm(n * (1 - soft) + o * soft)
        s.p.append(tri); s.n.append(np.repeat(n[:, None], 3, 1)); s.c.append(np.repeat(np.clip(col, 0, 1)[:, None], 3, 1))
    def obj(s, name, m):
        if not s.p: return
        p = np.concatenate(s.p).reshape(-1, 3); n = np.concatenate(s.n).reshape(-1, 3); c = np.concatenate(s.c).reshape(-1, 3)
        me = bpy.data.meshes.new(name); me.from_pydata((np.stack([p[:, 0], -p[:, 2], p[:, 1]], 1) * IN).tolist(), [], np.arange(len(p)).reshape(-1, 3).tolist())
        a = me.color_attributes.new('Col', 'FLOAT_COLOR', 'POINT'); a.data.foreach_set('color', np.hstack([c, np.ones((len(c), 1))]).ravel()); me.shade_smooth(); me.normals_split_custom_set(np.stack([n[:, 0], -n[:, 2], n[:, 1]], 1).tolist())
        o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); k = mat(m); me.materials.append(k); t = k.node_tree; q = t.nodes.new('ShaderNodeVertexColor'); q.layer_name = 'Col'; g = t.nodes.new('ShaderNodeGamma'); g.inputs[1].default_value = 2.2
        b = next(x for x in t.nodes if x.type == 'BSDF_PRINCIPLED'); t.links.new(q.outputs[0], g.inputs[0]); t.links.new(g.outputs[0], b.inputs['Base Color']); lib._parts.append(o)

def shape(kind):
    """Leaf outline in the unit square: x across (-.5 to .5), y along (0 to 1), z cup; triangles."""
    if kind == 'oval': p = [(0, 0, 0), (-.5, .45, .12), (0, .5, 0), (.5, .45, .12), (0, 1, -.06)]; t = [(0, 2, 1), (0, 3, 2), (1, 2, 4), (2, 3, 4)]
    elif kind == 'small': p = [(0, 0, 0), (-.5, .5, .1), (.5, .5, .1), (0, 1, 0)]; t = [(0, 2, 1), (1, 2, 3)]
    elif kind == 'strap': p = [(-.3, 0, 0), (.3, 0, 0), (-.5, .5, .05), (.5, .5, .05), (0, 1, -.1)]; t = [(0, 1, 3), (0, 3, 2), (2, 3, 4)]
    elif kind == 'needle': p = [(-.5, 0, 0), (.5, 0, 0), (0, 1, -.12)]; t = [(0, 1, 2)]
    elif kind == 'falcate':   # southern red oak: narrow curved side lobes and a long strap end
        p = [(0, 0, 0), (-.10, .35, 0), (.10, .35, 0), (-.5, .62, .08), (-.09, .55, 0), (.5, .58, .08), (.09, .5, 0), (-.28, .86, .04), (.07, .7, 0), (-.07, .7, 0), (.26, .84, .04), (.02, 1.05, -.05)]
        t = [(0, 2, 1), (1, 4, 3), (2, 5, 6), (1, 2, 6), (1, 6, 4), (4, 6, 8), (4, 8, 9), (9, 8, 11), (4, 9, 7), (6, 10, 8)]
    return np.array(p, float), np.array(t)

def leaves(S, at, along, kind, L, W, col, centre, vary=.16, soft=.6, roll=.7, droop=0):
    """Leaves from the points at, pointing along; L, W sizes; col: one color or one per leaf."""
    k = len(at); p, t = shape(kind); along = nrm(along + R.normal(0, .12, (k, 3))); along[:, 1] -= droop; along = nrm(along); side = nrm(np.cross(along, UP + R.normal(0, roll, (k, 3)) * .8)); up = np.cross(side, along); s = R.uniform(.75, 1.2, (k, 1, 1))
    v = at[:, None] + s * (p[None, :, 0, None] * W * side[:, None] + p[None, :, 1, None] * L * along[:, None] + p[None, :, 2, None] * L * up[:, None])
    c = np.broadcast_to(np.array(col, float), (k, 3)) * (1 + R.normal(0, vary, (k, 1))); c = c * (1 + R.normal(0, .04, (k, 3)))
    tri = v[:, t].reshape(-1, 3, 3); out = np.repeat(at - centre, len(t), 0) + UP * .15 * L; S.add(tri, np.repeat(c, len(t), 0), out, soft)

def stick(S, a, b, r0, r1, col, n=5):
    a, b = np.asarray(a, float), np.asarray(b, float); u, w = lib.frame(b - a); t = np.linspace(0, 2 * math.pi, n + 1); d = np.cos(t)[:, None] * u + np.sin(t)[:, None] * w; A, B = a + r0 * d, b + r1 * d
    tri = np.concatenate([np.stack([A[:-1], A[1:], B[1:]], 1), np.stack([A[:-1], B[1:], B[:-1]], 1)]); S.add(tri, np.array(col) * R.uniform(.82, 1.15, (len(tri), 1)), np.concatenate([d[:-1] + d[1:]] * 2), .95)

def shell(n, W, H, base=.12, fill=.35, top=2.2):
    """n points through the outer part of a mound: points and outward directions."""
    d = nrm(R.normal(0, 1, (n * 2, 3))); d = d[d[:, 1] > -.35][:n]; r = R.uniform(1 - fill, 1, (len(d), 1)); lump = 1 + .10 * np.sin(5 * d[:, :1] + 2) * np.cos(4 * d[:, 2:] + 1) + R.normal(0, .035, (len(d), 1)); c = np.array([0, H * base + H * (1 - base) * .42, 0]); e = d * r * lump
    return c + e * [W / 2, H * (1 - base) * np.where(1, .56, 0), W / 2], d, c

def core(S, c, W, H, col, k=.74):
    """A dark rough mound inside a shrub, so the middle reads as shade and not as daylight."""
    u, v = np.meshgrid(np.linspace(0, 2 * math.pi, 15), np.linspace(.02, math.pi * .70, 8)); r = k * (1 + .09 * np.sin(3 * u + 1) * np.sin(4 * v)); p = np.stack([c[0] + W / 2 * r * np.sin(v) * np.cos(u), c[1] + H * .5 * r * np.cos(v), c[2] + W / 2 * r * np.sin(v) * np.sin(u)], -1); p[:, -1] = p[:, 0]
    q = np.concatenate([np.stack([p[:-1, :-1], p[1:, :-1], p[1:, 1:]], 2).reshape(-1, 3, 3), np.stack([p[:-1, :-1], p[1:, 1:], p[:-1, 1:]], 2).reshape(-1, 3, 3)]); S.add(q, np.array(col) * R.uniform(.28, .48, (len(q), 1)), q.mean(1) - c, .7)

def blooms(S, at, out, size, col, petals=6, c2=None):
    """Open flowers: a ring of petals around each point."""
    for j in range(petals):
        a = 2 * math.pi * j / petals; u = nrm(np.cross(out, UP + .01)); w = np.cross(u, out); d = u * math.cos(a) + w * math.sin(a); leaves(S, at, d + out * .55, 'small', size / 2, size * .42, col if c2 is None or j % 2 else c2, at - out * 5, .07, .35, .1)

def shrub(code, W, H, n, kind, L, w, col, new=None, flower=None, along=.55, note='', stems=9, fill=.4, droop=0, rough=.42):
    """new: color of the young leaves at the tips. flower: (count, size, color, petals, cluster)."""
    M['leaf'] = ((.3, .4, .2), rough, 0, .5); g, f, b = Soup(), Soup(), Soup(); n, L, w = int(n * 1.5), L * 1.25, w * 1.3; p, d, c = shell(n, W, H, fill=fill); core(g, c, W, H, col); r = np.linalg.norm((p - c) / [W / 2, H * .5, W / 2], axis=1)
    k = np.clip(.55 + .5 * r, .5, 1.05)[:, None] * np.array(col)
    if new is not None: t = np.clip((r - .8) * 4 + d[:, 1] * .6 - .5, 0, 1)[:, None] * R.random((len(p), 1)); k = k * (1 - t) + np.array(new) * t
    leaves(g, p, d * along + UP * (1 - along) + R.normal(0, .45, d.shape), kind, L, w, k, c, droop=droop)
    for i in range(stems): a = 2 * math.pi * i / stems; q = np.array([math.cos(a), 0, math.sin(a)]); stick(b, q * W * .04, c + q * W * .26 + UP * H * .12, .16 * W / 24 + .08, .07, (.33, .25, .18), 4)
    if flower:
        m, s, fc, pe, cl = flower; i = R.permutation(np.where(d[:, 1] > -.1)[0])[:m]; q = c + (p[i] - c) / r[i, None] * 1.03
        if cl: q = np.repeat(q, cl, 0) + R.normal(0, s * .75, (len(q) * cl, 3)); o = np.repeat(d[i], cl, 0); blooms(f, q, nrm(o + UP * .4), s, fc, pe, np.array(fc) * [.98, .88, .75])
        else: blooms(f, q, nrm(d[i] + UP * .3), s, fc, pe)
    b.obj('stems', 'bark'); g.obj('leaves', 'leaf'); f.obj('flowers', 'flower'); save('plant_' + code, W, H, W, 'Plants', note)

def sedge():   # Carex oshimensis 'Everillo': arching lime-yellow blades
    S = Soup(); W, H, k = 18, 10, 330; M['leaf'] = ((.7, .75, .2), .4, 0, .6)
    for i in range(k):
        a, e = R.uniform(0, 2 * math.pi), R.uniform(.35, 1.0); d = np.array([math.cos(a), 0, math.sin(a)]); s = np.cross(d, UP); t = np.linspace(0, 1, 6); L = R.uniform(.8, 1.1); p = d * (t * e * 9.5 * L)[:, None] + UP * ((np.sin(t * 2.3) * H * (1.12 - .45 * e)) * L)[:, None] + d * R.uniform(0, 1.2); w = (.16 * (1 - t ** 3) + .01)[:, None] * s
        q = np.concatenate([np.stack([p[:-1] - w[:-1], p[:-1] + w[:-1], p[1:] + w[1:]], 1), np.stack([p[:-1] - w[:-1], p[1:] + w[1:], p[1:] - w[1:]], 1)]); c = np.array((.72, .78, .22)) * (.6 + .5 * np.concatenate([t[:-1], t[:-1]]))[:, None] * R.uniform(.85, 1.1); S.add(q, c, np.tile(d * .6 + UP, (len(q), 1)), .6)
    S.obj('blades', 'leaf'); save('plant_CARO', W, H, W, 'Plants', "Carex oshimensis 'Everillo', 8-12 in")

def fern():    # Osmunda cinnamomea: a vase of twice-cut fronds around the cinnamon fertile ones
    S, F = Soup(), Soup(); W, H = 20, 16; M['leaf'] = ((.4, .5, .2), .55, 0, .65)
    for i in range(15):
        a = i * 2.4 + R.normal(0, .2); d = np.array([math.cos(a), 0, math.sin(a)]); e = R.uniform(.55, 1.0); L = R.uniform(.85, 1.05); t = np.linspace(.12, 1, 17); pos = lambda t: d * (1 + (t ** 1.5) * 9.5 * e * L)[..., None] + UP * ((1.25 * t - .42 * t * t * e) * 16 * L * (1.1 - .25 * e))[..., None]
        p = pos(t); g = nrm(np.gradient(p, axis=0)); s = nrm(np.cross(g, UP)); stick(S, d, pos(np.array([.6]))[0], .12, .07, (.35, .42, .2), 3); ln = 3.1 * np.sin(np.clip(t * 1.02, 0, 1) * math.pi) ** .7 + .2
        for sg in (-1, 1):
            dr = s * sg + g * .35
            for m in (.3, .62, .95): leaves(S, p + dr * (ln * m * .55)[:, None], dr + g * .5, 'small', 1.25, .62, (.36, .52, .18), np.zeros(3), .1, .4, .25); leaves(S, p + dr * (ln * m * .55)[:, None], dr - g * .45, 'small', 1.1, .58, (.33, .49, .17), np.zeros(3), .1, .4, .25)
    for i in range(4):
        a = i * 1.6; d = np.array([math.cos(a), 0, math.sin(a)]); q = d * 1.2 + UP * 15; stick(F, d * .4, q, .13, .08, (.5, .3, .15), 4); t = np.linspace(.5, 1, 26)[:, None]; leaves(F, d * .4 * (1 - t) + q * t, nrm(R.normal(0, 1, (26, 3)) + UP), 'small', 1.0, .5, (.62, .34, .14), np.zeros(3), .1, .4)
    F.obj('fertile fronds', 'bark'); S.obj('fronds', 'leaf'); save('plant_OSMC', W, H, W, 'Plants', 'Osmunda cinnamomea, 12-18 in')

def jasmine():   # Trachelospermum asiaticum: a flat mat of small glossy leaves on runners, 18 in on center
    S, B = Soup(), Soup(); W, H = 24, 7; M['leaf'] = ((.2, .33, .14), .35, 0, .4); n = 460; a = R.uniform(0, 2 * math.pi, n); r = np.sqrt(R.random(n)) * 12; p = np.stack([r * np.cos(a), 1 + (1 - (r / 13) ** 2) * R.uniform(2.2, 5.6, n), r * np.sin(a)], 1)
    k = np.array((.16, .30, .12)) * R.uniform(.7, 1.25, (n, 1)); i = R.random(n) < .12; k[i] = (.45, .42, .18); leaves(S, p, np.stack([np.cos(a), np.full(n, .35), np.sin(a)], 1) + R.normal(0, .6, (n, 3)), 'small', 2.1, 1.15, k, np.array([0, -8., 0]))
    for i in range(7): b = i * .9; stick(B, (0, .3, 0), (10 * math.cos(b), 1.2, 10 * math.sin(b)), .1, .05, (.4, .26, .18), 3)
    B.obj('runners', 'bark'); S.obj('leaves', 'leaf'); save('plant_TRAA', W, H, W, 'Plants', 'Trachelospermum asiaticum, 6-8 in, 18 in o.c.')

def grow(B, a, d, L, r, depth, spec, tips, col):
    """One branch, bent a little, with its own side branches; collects the twig ends."""
    k = 3; p = np.array(a, float)
    for i in range(k):
        d = nrm(d + R.normal(0, spec['bend'], 3) + UP * spec['rise']); q = p + d * L / k; stick(B, p, q, r * (1 - .3 * i / k), r * (1 - .3 * (i + 1) / k), col, 5 if depth > 1 else 3 if depth < 1 else 4)
        if depth > 0 and i > 0 or depth > 0 and spec.get('low'):
            for _ in range(spec['split']):
                u, w = lib.frame(d); t = R.uniform(0, 2 * math.pi); s = u * math.cos(t) + w * math.sin(t); grow(B, q, nrm(d * spec['fwd'] + s), L * R.uniform(.5, .72), r * .55, depth - 1, spec, tips, col)
        p = q
        if depth == 0: tips.append((p.copy(), d.copy()))
    if depth: grow(B, p, d, L * .6, r * .6, depth - 1, spec, tips, col)

def scaffold(H, clear, r, n, spread, lean, spec, depth, col, cone=0, trunks=1):
    """A trunk with limbs up its height; cone: 1 shortens the upper limbs to a point."""
    B, tips = Soup(), []
    for k in range(trunks):
        b = 2 * math.pi * k / trunks + .4; o = np.array([math.cos(b), 0, math.sin(b)]) * (r * 1.6 if trunks > 1 else 0); top = o * (1 + H * .012) * (2.2 if trunks > 1 else 0) + UP * H * .93; m = 8; P = [o + (top - o) * t + (R.normal(0, r * .5, 3) * [1, 0, 1] if 0 < t < 1 else 0) for t in np.linspace(0, 1, m + 1)]
        for i in range(m): stick(B, P[i], P[i + 1], r * (1 - .85 * i / m) * (1.25 if i == 0 else 1), r * (1 - .85 * (i + 1) / m), col, 9)
        for i in range(n):
            t = clear + (.97 - clear) * (i + R.random() * .6) / n; a = i * 2.4 + k * 2; q = P[min(int(t * m), m - 1)] + (P[min(int(t * m) + 1, m)] - P[min(int(t * m), m - 1)]) * (t * m % 1); s = (t - clear) / (1 - clear); L = spread * ((1 - s) * cone + (1 - cone) * math.sin(math.pi * (.22 + .72 * s))) + spread * .12
            grow(B, q, nrm(np.array([math.cos(a), lean + s * .8, math.sin(a)])), L * .62, r * .36 * (1 - .6 * s), depth, spec, tips, col)
    return B, np.array([p for p, _ in tips]), np.array([d for _, d in tips])

def clusters(S, tip, d, k, r, kind, L, W, col, c, new=None, **kw):
    """k leaves around each twig end."""
    p = np.repeat(tip, k, 0) + R.normal(0, r, (len(tip) * k, 3)); e = np.repeat(d, k, 0) + R.normal(0, .8, p.shape); out = nrm(p - c); s = np.linalg.norm((p - c) / np.maximum(np.abs(p - c).max(0), 1), axis=1); q = np.array(col) * (np.clip(.62 + .45 * s, .55, 1.08) * (.9 + .14 * out[:, 1]))[:, None]
    if new is not None: i = R.random(len(p)) < .13; q[i] = new
    leaves(S, p, e, kind, L, W, q, c, **kw)

def tree(code, W, H, B, g, f, note): B.obj('wood', 'bark'); g.obj('foliage', 'leaf'); f.obj('flowers', 'flower'); save('plant_' + code, W, H, W, 'Plants', note)

def oak():       # Quercus falcata, 3 in caliper, 8-10 ft
    W, H = 66, 114; B, t, d = scaffold(H, .30, 1.6, 14, 34, .55, dict(bend=.16, rise=.07, split=1, fwd=1.1), 2, (.34, .30, .27)); g = Soup(); M['leaf'] = ((.25, .36, .14), .4, 0, .5); clusters(g, t, d, max(2, round(1300 / len(t))), 3.4, 'falcate', 7.2, 5.6, (.27, .39, .15), np.array([0, H * .62, 0]), new=(.38, .46, .18), droop=.35); tree('QUEF', W, H, B, g, Soup(), 'Quercus falcata, 3 in cal, 8-10 ft')

def cedar():     # Juniperus virginiana, 2.5 in caliper, 8-10 ft: dense cone of scale foliage
    W, H = 48, 112; B, t, d = scaffold(H, .05, 1.4, 34, 25, .5, dict(bend=.10, rise=.12, split=1, fwd=1.5), 1, (.45, .33, .25), cone=.9); g = Soup(); M['leaf'] = ((.2, .3, .17), .65, 0, .25); clusters(g, t, d * 1.6 + UP * .5, max(6, round(8000 / len(t))), 2.8, 'needle', 4.8, 1.5, (.20, .30, .17), np.array([0, H * .4, 0]), new=(.30, .37, .22), vary=.2); tree('JUNV', W, H, B, g, Soup(), 'Juniperus virginiana, 2.5 in cal, 8-10 ft')

def pine():      # Pinus palustris, 2.5 in caliper, 8-10 ft: few limbs, needles of 8-16 in in tufts at the ends
    W, H = 62, 112; B, t, d = scaffold(H, .28, 1.35, 11, 27, .75, dict(bend=.12, rise=.14, split=1, fwd=1.6), 1, (.42, .30, .22)); g = Soup(); M['leaf'] = ((.3, .43, .16), .5, 0, .4); t = np.vstack([t, [[0, H * .93, 0]]]); d = np.vstack([d, UP]); k = max(30, round(6500 / len(t)))
    p = np.repeat(t, k, 0); e = nrm(R.normal(0, 1, p.shape) + np.repeat(d, k, 0) * .9); p = p - np.repeat(d, k, 0) * R.uniform(0, 4, (len(p), 1)); leaves(g, p, e, 'needle', 11, .16, (.31, .45, .17), np.array([0, H * .5, 0]), .18, .5, droop=.18); tree('PINP', W, H, B, g, Soup(), 'Pinus palustris, 2.5 in cal, 8-10 ft')

def crape(code, W, H, bark, bloom, note):   # Lagerstroemia: several smooth trunks, panicles at the tips
    B, t, d = scaffold(H, .38, .85, 7, W * .50, 1.1, dict(bend=.12, rise=.10, split=1, fwd=1.3), 1, bark, trunks=4); g, f = Soup(), Soup(); M['leaf'] = ((.25, .38, .15), .4, 0, .5); c = np.array([0, H * .62, 0]); clusters(g, t, d, max(4, round(2600 / len(t))), 3.2, 'oval', 3.5, 2.0, (.24, .37, .15), c, new=(.45, .33, .18))
    o = np.argsort(-((t - c) / [W / 2, H * .4, W / 2] @ np.array([0, .8, 0]) + np.linalg.norm((t - c) / [W / 2, H * .4, W / 2], axis=1)))[:46]; k = 26; h = R.random((len(o) * k, 1)); p = np.repeat(t[o], k, 0) + UP * h * 8 + np.repeat(d[o], k, 0) * 2 + R.normal(0, 1.7, (len(o) * k, 3)) * (1.1 - h); leaves(f, p, R.normal(0, 1, p.shape), 'small', 1.9, 1.5, bloom, c, .12); tree(code, W, H, B, g, f, note)

def laurel():    # Prunus caroliniana, 7-8 ft: dense glossy evergreen pyramid
    W, H = 44, 90; B, t, d = scaffold(H, .06, 1.0, 26, 23, .7, dict(bend=.12, rise=.10, split=1, fwd=1.2), 1, (.30, .26, .24), cone=.65); g = Soup(); M['leaf'] = ((.16, .3, .12), .28, 0, .4); clusters(g, t, d, max(5, round(4200 / len(t))), 2.8, 'oval', 3.6, 1.6, (.17, .32, .12), np.array([0, H * .45, 0]), new=(.36, .46, .18)); tree('PRUC', W, H, B, g, Soup(), 'Prunus caroliniana, 15 gal, 7-8 ft')

def sabal():     # Sabal palmetto, B&B, 8-14 ft trunks: booted trunk, costapalmate fans with drooping segments
    W, H = 110, 178; B, g = Soup(), Soup(); T = 128; m = 26; M['leaf'] = ((.3, .42, .2), .45, 0, .45); y = np.linspace(0, T, m + 1); rr = 5.6 + .5 * np.sin(y * .05) + np.where(y < 8, (8 - y) * .22, 0)
    for i in range(m): stick(B, (0, y[i], 0), (0, y[i + 1], 0), rr[i] * (1.03 if i % 2 else .98), rr[i + 1], (.46, .42, .37), 14)
    for i in range(70): a = i * 2.39996; h = T * .52 + i * T * .0068; o = np.array([math.cos(a), 0, math.sin(a)]); stick(B, o * 5.2 + UP * h, o * 8.6 + UP * (h + 6.5), 1.7, .8, (.50, .40, .28), 4)      # old leaf bases
    for i in range(24):
        a = i * 2.39996; e = 1.35 - i / 24 * 1.75; o = np.array([math.cos(a), 0, math.sin(a)]); dr = nrm(o * math.cos(e) + UP * math.sin(e)); s = np.cross(o, UP); b = o * 4 + UP * (T - 2 + 8 * (1 - i / 24)); L = 24; q = b + dr * L - UP * 3 * (1 - math.sin(max(e, 0))); stick(B, b, q, .75, .45, (.42, .48, .24), 4); n = 34; w = np.linspace(-2.2, 2.2, n); up = nrm(np.cross(s, dr)); up = up * np.sign(up[1] + 1e-6)
        for x in w:
            f = nrm(dr * math.cos(x) + s * math.sin(x) + up * .10); ln = 31 * (1 - .10 * abs(x)); p0 = q + dr * 3 * math.cos(x / 2); p1 = p0 + f * ln * .55 + up * 1.5; p2 = p1 + nrm(f - UP * (.55 + .25 * abs(x))) * ln * .5; t = nrm(np.cross(f, up)); w0, w1 = t * .25, t * .95; k = np.array((.30, .43, .20)) * R.uniform(.8, 1.15) * (1.0 if i < 20 else .9)
            g.add(np.array([[p0 - w0, p0 + w0, p1 + w1], [p0 - w0, p1 + w1, p1 - w1], [p1 - w1, p1 + w1, p2]]), np.tile(k, (3, 1)), np.tile(up + f * .2, (3, 1)), .45)
    tree('SABP', W, H, B, g, Soup(), 'Sabal palmetto, B&B, 8-14 ft')

ALL = dict(
    AZAR=lambda: shrub('AZAR', 24, 21, 1150, 'oval', 1.9, .75, (.22, .35, .13), (.36, .42, .16), (34, 2.6, (.90, .22, .42), 6, 0), note="Azalea 'Roblee' Autumn Sangria Encore, 18-24 in"),
    AZAS=lambda: shrub('AZAS', 18, 11, 800, 'oval', 1.6, .65, (.23, .36, .14), (.36, .42, .16), (30, 2.2, (.74, .45, .78), 6, 0), note="Azalea 'Robles' Autumn Lilac Encore, 8-12 in"),
    AZAV=lambda: shrub('AZAV', 20, 15, 900, 'oval', 1.6, .65, (.23, .37, .14), (.38, .46, .18), (32, 2.3, (.96, .95, .90), 6, 0), note="Azalea 'Roblev' Autumn Ivory Encore, 12-18 in"),
    VIBD=lambda: shrub('VIBD', 30, 32, 1900, 'small', 1.3, .7, (.20, .34, .12), (.38, .45, .18), note="Viburnum obovatum 'Densa', 24-36 in", rough=.35),
    VIBM=lambda: shrub('VIBM', 16, 11, 1100, 'small', .95, .5, (.21, .35, .13), (.40, .45, .18), note="Viburnum obovatum 'Mrs. Schiller's Delight', 8-12 in", rough=.35),
    PODM=lambda: shrub('PODM', 16, 16, 1000, 'strap', 2.4, .34, (.15, .29, .13), (.38, .48, .20), along=.4, note="Podocarpus macrophyllus 'Dwarf Pringles', 12-18 in", rough=.35),
    PYRN=lambda: shrub('PYRN', 16, 11, 1300, 'small', .75, .36, (.17, .32, .11), (.36, .46, .17), note="Pyracomeles 'NCXP1' Juke Box, 8-12 in", rough=.3),
    ILEC=lambda: shrub('ILEC', 18, 18, 1300, 'small', 1.35, .5, (.14, .26, .10), (.28, .38, .15), along=.45, note="Ilex glabra 'Compacta'", rough=.35),
    LANC=lambda: shrub('LANC', 24, 14, 850, 'oval', 1.7, 1.05, (.30, .42, .17), (.42, .50, .20), (46, .55, (.96, .78, .16), 4, 7), note="Lantana 'Chapel Hill Yellow'", rough=.7),
    OSMC=fern, CARO=sedge, TRAA=jasmine, QUEF=oak, JUNV=cedar, PINP=pine, PRUC=laurel, SABP=sabal,
    LAGT=lambda: crape('LAGT', 60, 108, (.58, .47, .38), (.83, .16, .40), "Lagerstroemia 'Tanto', 8-10 ft"), LANA=lambda: crape('LANA', 72, 132, (.60, .36, .22), (.96, .95, .93), "Lagerstroemia 'Natchez', 10-12 ft"))
want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
for k, f in ALL.items():
    if not want or k in want: R = np.random.default_rng(sum(map(ord, k))); reset(); f()
