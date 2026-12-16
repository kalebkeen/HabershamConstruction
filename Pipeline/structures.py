"""Structures A to D (sheets A2.0 to A3.0 of the structures set) in feet, local frame: x along the ridge,
y across from the back row of columns to the gate side, z up from the top of slab."""
import numpy as np
from meshout import box_tris, beam_tris
from arch import Builder, COL, half_pipe, lap_gable
F = .3048
WOODC, SHING, WHT, PTC, MET = (.80, .66, .44, 1), COL['Roof_Shingle'], (1, 1, 1, 1), COL['Wood_PT'], (.75, .76, .77, 1)


class Struct:
    def __init__(s, store): s.b = Builder(store); s.G = {}

    def add(s, cat, col, T, kind='hm'): s.G.setdefault((cat, kind), []).append((np.asarray(T, float) * F, col))
    def box(s, cat, col, *b, **k): s.add(cat, col, box_tris(*b), **k)
    def beam(s, cat, col, p, q, w, t, up=(0, 0, 1), **k): s.add(cat, col, beam_tris(p, q, w, t, up), **k)

    def done(s, mirror=None):
        for (cat, kind), G in s.G.items():
            if mirror is not None: G = [((t * [-1, 1, 1] + [mirror * F, 0, 0])[:, ::-1], c) for t, c in G]
            s.b.mesh('EX', cat, kind, G, trust='plans')
        return s.b.e


def pavilion(s, L, bays, D=12., slab=True):
    if slab: s.box('struct_slab', (.76, .76, .74, 1), -.125, -.125, -.4, L + .125, D + .125, 0)
    c = .4167; xs = [min(max(L * i / bays, c), L - c) for i in range(bays + 1)]
    for x in xs:
        for y in (c, D - c):
            s.box('struct_footing', (.62, .62, .6, 1), x - 1, y - 1, -2.2, x + 1, y + 1, -1.2)
            s.box('pavilion_structure', PTC, x - .3, y - .3, 0 if slab else -1.2, x + .3, y + .3, 8.875)
            s.box('struct_trim', WHT, x - c, y - c, 0, x + c, y + c, 8.875)
    for y in (c, D - c):
        s.box('pavilion_structure', WOODC, 0, y - .25, 8.875, L, y + .25, 10.)
        s.box('struct_trim', WHT, -.03, y - .32, 8.86, L + .03, y + .32, 9.95)
    for x in (c, L - c):
        s.box('pavilion_structure', WOODC, x - .25, .7, 8.875, x + .25, D - .7, 10.)
        s.box('struct_trim', WHT, x - .32, .7, 8.86, x + .32, D - .7, 9.95)
    s.box('struct_trim', (.97, .97, .96, 1), .5, .5, 9.96, L - .5, D - .5, 10.0)
    m = 2 / 3; half = D / 2; zr = 10.15 + half * m; ey = -1.333      # 8/12, 1'-4" eaves, 1'-0" gable overhang
    z = lambda y: zr - abs(y - half) * m
    x = -1.
    while x <= L + 1.01:
        for a in (ey, D - ey): s.beam('pavilion_structure', WOODC, (x, a, z(a) - .25), (x, half, zr - .25), .458, .125)
        if 0 <= x <= L: s.box('pavilion_structure', WOODC, x - .06, 0, 10., x + .06, D, 10.6)
        x += 1.333
    s.box('pavilion_structure', WOODC, -1, half - .06, zr - .7, L + 1, half + .06, zr - .05)
    for cat, t0, t1, col in (('struct_roof_deck', .0, .05, (.76, .62, .42, 1)), ('struct_roof', .055, .1, SHING)):
        for a in (ey, D - ey):
            q = [(-1, a, z(a) + t0), (L + 1, a, z(a) + t0), (L + 1, half, zr + t0), (-1, half, zr + t0)]
            u = [(p[0], p[1], p[2] + t1 - t0) for p in q]
            if a > half: q, u = q[::-1], u[::-1]
            T = [(u[0], u[1], u[2]), (u[0], u[2], u[3]), (q[0], q[2], q[1]), (q[0], q[3], q[2])]
            for i in range(4): j = (i + 1) % 4; T += [(q[i], q[j], u[j]), (q[i], u[j], u[i])]
            s.add(cat, col, T)
    for a, o in ((ey, -1), (D - ey, 1)):
        s.box('struct_trim', WHT, -1, min(a, a + o * .09), z(a) - .62, L + 1, max(a, a + o * .09), z(a) + .02)
        g = [np.array([x, a + o * .34, z(a) - .05]) for x in (-1, L + 1)]
        s.add('struct_trim', MET, half_pipe(*(g if o < 0 else g[::-1]), .25), 'hf')
        for dx in ((L / 2,) if L < 30 else (0.5, L - .5)):
            y = -.33 if o < 0 else D + .03
            s.box('struct_trim', MET, dx - .16, y, .3, dx + .16, y + .3, 9.2, kind='hf')
    for x, o in ((0, -1), (L, 1)):
        Q = np.array([[(0, x, 10.), (D, x, 10.), (half, x, zr - .12)]]) * F
        G = lap_gable(Q, o, x * F + o * .02)[:, ::-1][:, :, [1, 0, 2]] / F
        s.add('struct_trim', WHT, G)
        for a in (ey, D - ey): s.beam('struct_trim', WHT, (x + o * 1.03, a, z(a) - .28), (x + o * 1.03, half, zr - .28), .6, .08)


def boards(s, cat, p, q, z0=.4, z1=6., t=.06):
    """1x4 boards spaced 3/4 in between two points."""
    z = z0
    while z + .29 <= z1 + .01: s.beam(cat, PTC, (*p, z + .146), (*q, z + .146), .292, t); z += .354


def enclosure(s, x0, x1, D=12., person='back', divider=False):
    def post(x, y, w): s.box('pavilion_structure', PTC, x - w, y - w, 0, x + w, y + w, 6.6)
    W = x1 - x0
    for x, y in ((x0, .3), (x1, .3), (x0, D - .3), (x1, D - .3)):
        if not (divider and x == x0): post(x, y, .33)
    for x, y in ((x0, D / 2), (x1, D / 2), (x0 + W * .4, .3), (x1 - 3.95, .3)): post(x, y, .25)
    boards(s, 'pavilion_structure', (x0, .5), (x0, D - .5)); boards(s, 'pavilion_structure', (x0 + .3, .3), (x1 - 4.2, .3))
    if person == 'back':
        boards(s, 'pavilion_structure', (x1, .5), (x1, D - .5)); boards(s, 'struct_gates', (x1 - 3.65, .3), (x1 - .4, .3), .45)
    else:
        boards(s, 'pavilion_structure', (x1 - 3.7, .3), (x1 - .3, .3)); boards(s, 'pavilion_structure', (x1, 4.2), (x1, D - .5))
        boards(s, 'struct_gates', (x1, .6), (x1, 3.95), .45)
    gates(s, x0 + .35, x1 - .35, D - .3)


def gates(s, a, b, y, cat='struct_gates'):
    m = (a + b) / 2; c = (.25, .25, .26, 1)
    for p, q in ((a, m - .04), (m + .04, b)):
        boards(s, cat, (p, y), (q, y), .45, 5.95)
        s.box(cat, c, p, y - .13, .45, p + .12, y - .04, 5.95); s.box(cat, c, q - .12, y - .13, .45, q, y - .04, 5.95)
        s.box(cat, c, p, y - .13, 5.8, q, y - .04, 5.95); s.box(cat, c, p, y - .13, .45, q, y - .04, .6)


def mailbox(s, x, y, w=2.6, d=1.5):
    s.box('mailboxes', (.35, .33, .30, 1), x - d / 2, y - w / 2, .9, x + d / 2, y + w / 2, 5.2, kind='hf')
    s.box('mailboxes', (.25, .24, .22, 1), x - .3, y - .5, 0, x + .3, y + .5, .9, kind='hf')
    for i in range(3):
        for j in range(5):
            s.box('mailboxes', (.62, .58, .50, 1), x - d / 2 - .02, y - w / 2 + .1 + i * .8, 1.1 + j * .8, x - d / 2, y - w / 2 + .85 + i * .8, 1.82 + j * .8, kind='hf')


def bikes(s, x, y, w=5., d=3.):
    c = (.16, .17, .18, 1)
    for yy in (y - d / 2, y + d / 2):
        s.beam('bike_racks', c, (x - w / 2, yy, 2.6), (x + w / 2, yy, 2.6), .16, .16, kind='hf')
        for xx in (x - w / 2, x + w / 2): s.beam('bike_racks', c, (xx, yy, 0), (xx, yy, 2.6), .16, .16, kind='hf')
    for i in range(7):
        xx = x - w / 2 + w * i / 6; s.beam('bike_racks', c, (xx, y - d / 2, .5), (xx, y + d / 2, .5), .08, .08, kind='hf')


def build(kind, store, mirror=False):
    s = Struct(store); w = 16.
    if kind == 'A':
        pavilion(s, 16., 2); mailbox(s, 6.8, 7.6); mailbox(s, 6.8, 4.4); bikes(s, 11.8, 6., 4.8, 3.2)
    elif kind == 'B':
        enclosure(s, 0, 16., person='side')
    elif kind == 'C':
        pavilion(s, 24., 3); w = 39.54
        for y in (1.9, 4.8, 7.8, 10.6): mailbox(s, 17.4, y)
        bikes(s, 4.2, 6.); bikes(s, 11.8, 6.); enclosure(s, 24., 39.54, divider=True)
        s.box('struct_slab', (.76, .76, .74, 1), 24.125, -.125, -.4, 39.67, 12.125, 0)
    elif kind == 'D':
        pavilion(s, 56., 7, slab=False); bikes(s, 52., 6., 4.8, 3.2); w = 56.
        s.box('struct_slab', (.76, .76, .74, 1), 48.9, 1., -.35, 55., 11., .02)
        for i in range(7):
            x = 8. * i + (.4 if i == 0 else 0)
            boards(s, 'pavilion_structure', (x, .8), (x, 11.2))
            if i < 6: boards(s, 'pavilion_structure', (8. * i + .8, .4), (8. * i + 7.5, .4)); gates(s, 8. * i + .85, 8. * i + 7.55, 11.6)
    return s.done(w if mirror else None)
