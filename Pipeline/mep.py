"""Lights, outlets, wiring, ducts and pipes of one building, in the building frame.

Positions: out/mep.json (read_mep.py), measured from sheets M2.x, E2.x and P2.x of the bid set of 07.24.26, and the
overall plans M2.1, E2.1 and P2.1 for what is outside the apartments. Fixture sizes and heights: light fixture schedule E5.1,
equipment schedules M1.1, risers P4.1. The plans are diagrams: they give no heights for pipe, duct and cable, so those are
run in the floor trusses (attic on floor 3) and cables and water lines take square routes. Those carry trust 'assumed'.
"""
import json, math, os
import numpy as np
from meshout import box_tris, beam_tris
from casework import Unit, cylinder, WALL
from arch import PRIMED

FT, IN = .3048, .0254
DATA = json.load(open(os.path.dirname(os.path.abspath(__file__)) + '/out/mep.json'))
WHITE = (.95, .95, .94, 1); DARK = (.09, .09, .10, 1); GLOW = (1, .96, .86, 1); STEEL = (.70, .72, .74, 1); PVC = (.93, .93, .90, 1)
COLD = (.16, .42, .80, 1); HOT = (.82, .20, .16, 1); CABLE = (.94, .80, .22, 1); BOX = (.20, .38, .74, 1); LINESET = (.10, .10, .11, 1); ORANGE = (.88, .42, .17, 1)

def tube(p, q, r, n=8):
    """A round pipe from p to q."""
    p, q = np.asarray(p, float), np.asarray(q, float); d = q - p; L = np.linalg.norm(d)
    if L < 1e-4: return np.zeros((0, 3, 3))
    d /= L; a = np.cross(d, (0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0)); a /= np.linalg.norm(a); b = np.cross(d, a); T = []
    R = [a * math.cos(2 * math.pi * k / n) * r + b * math.sin(2 * math.pi * k / n) * r for k in range(n)]
    for u, v in zip(R, R[1:] + R[:1]): T += [(p + u, p + v, q + v), (p + u, q + v, q + u), (p, p + v, p + u), (q, q + u, q + v)]
    return np.array(T)

def prism(a, b):
    """A solid between two matching outlines (convex or star-shaped from their first point)."""
    a, b = np.asarray(a, float), np.asarray(b, float); n = len(a); T = [(a[0], a[i + 1], a[i]) for i in range(1, n - 1)] + [(b[0], b[i], b[i + 1]) for i in range(1, n - 1)]
    for i in range(n): j = (i + 1) % n; T += [(a[i], a[j], b[j]), (a[i], b[j], b[i])]
    T = np.array(T); c = np.concatenate([a, b]).mean(0); N = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); f = (N * (T.mean(1) - c)).sum(1) < 0; T[f] = T[f][:, ::-1]; return T

def run(P, r, n=8): return np.concatenate([tube(a, b, r, n) for a, b in zip(P, P[1:])])

class Walls:
    """Finds the wall face a device hangs on: the plan symbol stands a few inches off it."""
    def __init__(s, E):
        s.f = []; s.windows = [e for e in E if e['category'] == 'windows']
        for e in E:
            bar = e['category'] == 'cabinets' and .05 < e['size'][2] < .12 and e['size'][0] > 2      # the half wall behind the sink
            if bar or e['shape'] == 'box' and e['category'] in ('drywall', 'stucco', 'siding') and e['size'][2] < .06 and e['size'][1] > .2:
                ax = 0 if abs(e['rot'] % 180 - 90) < 1 else 1; s.f.append((ax, e['c'][ax], e['size'][2] / 2, e['c'][1 - ax], e['size'][0] / 2, e['c'][2], e['size'][1] / 2))
        s.f = np.array(s.f)
    def riser(s, c, z, zr):
        """The way up for the cable of a box at c, height z, to zr: straight, or under the sill and up beside the window it stands below."""
        for w in s.windows:
            a = 0 if w['size'][0] > w['size'][2] else 1; h = w['size'][0 if a == 0 else 2] / 2; lo, hi = w['c'][2] - w['size'][1] / 2, w['c'][2] + w['size'][1] / 2; d = c[a] - w['c'][a]
            if abs(d) < h + .02 and abs(c[1 - a] - w['c'][1 - a]) < .25 and z < hi < zr:
                zj = max(z + .02, lo - .08); q = list(c); q[a] = w['c'][a] + (h + .06) * (1 if d >= 0 else -1); return [(*c, z), (*c, zj), (*q, zj), (*q, zr)]
        return [(*c, z), (*c, zr)]
    def face(s, p, ax, z, reach=.32):
        f = s.f; m = (f[:, 0] == ax) & (np.abs(f[:, 3] - p[1 - ax]) < f[:, 4] + .02) & (np.abs(f[:, 5] - z) < f[:, 6]) & (np.abs(f[:, 1] - p[ax]) < reach); f = f[m]
        if not len(f): return None
        k = f[np.argmin(np.abs(f[:, 1] - p[ax]))]; sg = 1. if p[ax] > k[1] else -1.
        q = list(p); q[ax] = k[1] + sg * k[2]; return (q, (sg, 0.) if ax == 0 else (0., sg))

class Mep(Unit):
    """One apartment. at(u, v) gives building meters; everything below is placed through it."""
    def at(s, u, v): return (s.x0 + s.dx * u * FT, s.y0 + s.dy * v * FT)
    def sheet(s, cat, G, trust='plans', level=None, **k):
        """Many small parts of one system as one record, drawn and clicked by their own shape."""
        G = [(np.asarray(t), c) for t, c in G if len(t)]
        if G: s.B.mesh(level or s.level, cat, 'hm', G, uniform=True, trust=trust, **k)
    def plate(s, cat, u, v, ax, h, w, t, tall, color='#f2f2ef', reach=.32, trust='plans', **k):
        """A cover plate on the nearest wall, h in above the floor. Returns (point on the wall, direction it faces)."""
        z = s.z0 + h * IN; p = s.at(u, v); f = s.W.face(p, ax, z, reach) or s.W.face(p, ax, z, .75)
        if f is None: s.miss.append((s.level, round(u, 1), round(v, 1), cat)); f = (list(p), (0, s.dy) if ax else (s.dx, 0))
        (x, y), n = f
        s.B.e.append(dict(level=s.level, category=cat, shape='box', c=(x + n[0] * t / 2, y + n[1] * t / 2, z), size=(w, tall, t), rot=math.degrees(math.atan2(n[1], n[0])) + 90, color=color, trust=trust, **k)); return (x, y, z), n
    def hung(s, cat, parts, p, n, light=None, kind='hf', trust='plans', **k):
        """Parts given as (tris, color) in x along the wall, y out from it, z up, set at p facing n."""
        n = np.array(n, float); t = np.array([n[1], -n[0]]); G = []
        for T, c in parts: T = np.asarray(T, float); G.append((np.stack([p[0] + T[..., 0] * t[0] + T[..., 1] * n[0], p[1] + T[..., 0] * t[1] + T[..., 1] * n[1], p[2] + T[..., 2]], -1), c))
        if light in ('P', 'T'): k['light'] = dict(type=light)
        elif light: k['light'] = dict(type=light, dir=[round(float(n[0]), 4), round(float(-n[1]), 4)])
        s.B.mesh(s.level, cat, kind, G, trust=trust, **k)

    # --- light fixtures, by type on E5.1
    def lantern(s, p, n, typ, w=6.5, h=9.25, d=7.75):
        w, h, d = w * IN, h * IN, d * IN; e = .012; P = [(box_tris(-w / 3, 0, -h / 3, w / 3, .02, h / 3), DARK), (box_tris(-w / 2, d - w, h / 2 - .03, w / 2, d, h / 2), DARK), (box_tris(-w / 2, d - w, -h / 2, w / 2, d, -h / 2 + .02), DARK),
                                                 (box_tris(-.01, 0, h / 2 - .02, .01, d - w / 2, h / 2), DARK), (box_tris(-w / 2 + e, d - w + e, -h / 2 + .02, w / 2 - e, d - e, h / 2 - .03), GLOW)]
        for x in (-w / 2, w / 2 - e):
            for y in (d - w, d - e): P.append((box_tris(x, y, -h / 2, x + e, y + e, h / 2), DARK))
        s.hung('electrical_devices', P, p, n, typ)
    def lights(s, D):
        zc = s.z0 + s.hc - .036; add = lambda typ, p, parts: s.hung('electrical_devices', parts, p, (0, 1), typ)
        for u, v in D['L']:
            x, y = s.at(u, v); s.B.e.append(dict(level=s.level, category='electrical_devices', shape='cylinder', c=(x, y, zc - .013), size=(.19, .026, .19), rot=0, fixture='can_light', light=dict(type='L'), trust='plans'))
        for u, v in D['P']:      # pendant: bottom 36 in over the counter
            b = s.z0 + (36 + (33.5 if s.ada else 36)) * IN; s.hung('electrical_devices', [(cylinder(0, 0, .10, 0, .26, 12), GLOW), (cylinder(0, 0, .035, .26, .33, 8), DARK), (cylinder(0, 0, .006, .33, zc - b - .02, 6), DARK), (cylinder(0, 0, .06, zc - b - .02, zc - b, 12), DARK)], (*s.at(u, v), b), (0, 1), 'P')
        for u, v in D['T']:      # track, 29 in, four heads
            a = 29 * IN / 2; P = [(box_tris(-a, -.02, -.03, a, .02, 0), DARK)]
            for k in range(4): x = -a + (k + .5) * a / 2; P += [(cylinder(x, 0, .03, -.15, -.05, 8), DARK), (cylinder(x, 0, .026, -.156, -.15, 8), GLOW), (cylinder(x, 0, .006, -.05, -.03, 6), DARK)]
            s.hung('electrical_devices', P, (*s.at(u, v), zc), (0, 1), 'T')
        for u, v in D['C']:      # vanity bar, 32 in, four lamps, over the mirror
            a = 16 * IN; P = [(box_tris(-a, 0, -.04, a, .03, .04), STEEL)]
            for k in range(4): x = -a + (k + .5) * a / 2; P += [(cylinder(x, .085, .045, -.10, .03, 10), GLOW), (box_tris(x - .01, .03, -.01, x + .01, .085, .01), STEEL)]
            h = 88 if s.level == 'L3' else 94; x, y = s.at(u, v); f = s.W.face((x, y), 1, s.z0 + h * IN); s.hung('electrical_devices', P, (*(f[0] if f else (x, y)), s.z0 + h * IN), (0, s.dy), 'C')
        for u, v in D['A']:      # lantern: 78 in at the entry, over the patio door at the back
            ax = 0 if v < 20 else 1; h = 78 if ax == 0 else 115; p = s.at(u, v); f = s.W.face(p, ax, s.z0 + h * IN, .5)
            if f is None and ax: f = (s.at(u, 24.42), (0, s.dy))      # the cladding over the patio door is one shape with the wall's
            if f is None: s.miss.append((s.level, round(u, 1), round(v, 1), 'lantern')); continue
            s.lantern((*f[0], s.z0 + h * IN), f[1], 'A')
        for k, (u, v) in enumerate(D['H']):      # 52 in fan, no light kit; longer rods where E5.1 lists them
            living = abs(u - (23.3 if s.two else 10.6)) < 1; rod = 12 if living and s.level != 'L2' else 4 if s.level == 'L3' else 0; z = -(rod + 5) * IN
            P = [(cylinder(0, 0, .07, -.05, 0, 12), DARK), (cylinder(0, 0, .0125, z, 0, 6), DARK), (cylinder(0, 0, .11, z - .10, z, 14), DARK)]
            for b in range(5):
                a = 2 * math.pi * b / 5 + .2; d = np.array([math.cos(a), math.sin(a), 0]); P.append((beam_tris(d * .10 + [0, 0, z - .05], d * .66 + [0, 0, z - .05], .010, .13), (.35, .25, .17, 1)))
            s.hung('electrical_trim', P, (*s.at(u, v), zc), (0, 1))

    # --- outlets, switches, panels, and the boxes and cable behind them
    def devices(s, D):
        W = []      # (point on the wall or ceiling, height) of every box, for the cable
        LOW = []      # boxes in the half wall behind the sink: fed from the floor
        bath = lambda u, v: v < 3.2 and (u > 34 or 12.6 < u < 17.6) if s.two else (v < 3.2 and u > 21)
        kit = (17.2, 27.5) if s.two else (4.4, 14.8)
        for u, v, ax, gfi in D['outlet']:
            t = .008
            if 9.9 < v < 10.4 and (u > 24.4 if s.two else u < 7.4):      # on the end of the half wall
                d = s.dx if s.two else -s.dx; x, y = s.at(24.34 if s.two else 7.46, 10.12); s.B.e.append(dict(level=s.level, category='electrical_trim', shape='box', c=(x + d * .01, y, s.z0 + 18 * IN), size=(.070, .114, .02), rot=90 if d > 0 else -90, color='#f2f2ef', trust='plans')); LOW.append(((x, y, s.z0 + 18 * IN), (d, 0))); continue
            if v > 24: h = 18; t = .05                                                             # weatherproof, on the patio
            elif v > 9 and kit[0] + (2 if s.two else 1.5) < u < kit[1] - .2 and v < 10.4: h = 18    # dishwasher and disposal, in the bar
            elif v < 9.9 and kit[0] < u < kit[1]: h = 44; t = .02                                   # over the counters; plates_on_tile.py sets it on the tile
            elif bath(u, v) or gfi: h = 44
            elif v < 1 and (27 < u < 33 if s.two else 16 < u < 20): h = 42                         # washer and dryer
            else: h = 18
            p, n = s.plate('electrical_trim', u, v, int(ax), h, .070, t, .114); (LOW if 9.3 < v < 10.4 and (17.6 < u < 24.4 if s.two else 7.4 < u < 14.2) else W).append((p, n))
        for u, v, ax in D['switch']: W.append(s.plate('electrical_trim', u, v, int(ax), 44 if s.ada else 48, .070, .008, .114))
        for u, v in D['tv']: s.plate('electrical_trim', u, v, 0, 60, .12, .008, .114)
        for u, v in D['data']: s.plate('electrical_trim', u, v, 0, 18, .070, .008, .114)
        for u, v in D['horn']: s.plate('fire_alarm_devices', u, v, 0, 84, .13, .05, .13, '#c0392b')
        for u, v in D['disc']: W.append(s.plate('electrical_trim', u, v, 0, 66, .13, .07, .22, '#8d9399'))
        u, v = D['panel'][0]; k = []
        for dv, name in ((-.35, 1), (.35, 0)) if not s.two else ((-.4, 1), (.4, 0)): k.append(s.plate('electrical_trim', u, v + dv * 1.0, 0, 60, .19 if not name else .36, .012, .62 if not name else .76, '#b9bec2', reach=.45))
        panel = k[0][0]; zc = s.z0 + s.hc; G = []; zr = zc + .05; way = {}
        for (x, y, z), n in W:
            c = (x - n[0] * .03, y - n[1] * .03); G += [(box_tris(c[0] - .03, c[1] - .03, z - .05, c[0] + .03, c[1] + .03, z + .05), BOX)]; P = s.W.riser(c, z + .05, zr); way[c] = P[-1][:2]
            G += [(beam_tris(a, b, .012, .012), CABLE) for a, b in zip(P, P[1:])]
        Q = [way[(x - n[0] * .03, y - n[1] * .03)] for (x, y, z), n in W]      # where each cable comes up into the floor above
        for k in 'LPTHC':
            for u, v in D[k]:
                x, y = s.at(u, v); Q.append((x, y)); G.append((box_tris(x - .05, y - .05, zc + .005, x + .05, y + .05, zc + .05), BOX))
        G.append((beam_tris((panel[0], panel[1], panel[2]), (panel[0], panel[1], zr), .05, .05), CABLE))
        zl = -.45 if s.level == 'L1' else s.z0 - .15      # under the slab, or in the floor below
        for (x, y, z), n in LOW:
            c = (x - n[0] * .03, y - n[1] * .03); G += [(box_tris(c[0] - .03, c[1] - .03, z - .05, c[0] + .03, c[1] + .03, z + .05), BOX), (beam_tris((*c, z - .05), (*c, zl), .012, .012), CABLE), (beam_tris((*c, zl), (panel[0], c[1], zl), .012, .012), CABLE), (beam_tris((panel[0], c[1], zl), (panel[0], panel[1], zl), .012, .012), CABLE)]
        if LOW: G.append((beam_tris((panel[0], panel[1], zl), panel, .03, .03), CABLE))
        for x, y in Q:      # square runs in the trusses to over the panel
            if abs(x - panel[0]) > .02: G.append((beam_tris((x, y, zr), (panel[0], y, zr), .012, .012), CABLE))
        ys = [y for _, y in Q] + [panel[1]]; G.append((beam_tris((panel[0], min(ys), zr), (panel[0], max(ys), zr), .05, .05), CABLE))
        s.sheet('electrical_rough', G, 'assumed')
        F = []; S = [s.at(u, v) for u, v in D['smoke']]
        for (u, v), (x, y) in zip(D['smoke'], S):
            s.B.e.append(dict(level=s.level, category='fire_alarm_devices', shape='cylinder', c=(x, y, zc - .036 - .02), size=(.14, .04, .14), rot=0, color='#f4f4f1', trust='plans')); F.append((box_tris(x - .05, y - .05, zc + .005, x + .05, y + .05, zc + .05), ORANGE))
        for a, b in zip(S, S[1:] + [panel[:2]]):
            for p, q in ((a, (b[0], a[1])), ((b[0], a[1]), b)):
                if math.dist(p, q) > .02: F.append((beam_tris((*p, zr + .03), (*q, zr + .03), .012, .012), ORANGE))
        s.sheet('fire_alarm_rough', F, 'assumed')

    # --- ducts
    def hvac(s, D):
        zc = s.z0 + s.hc; zd = zc + .22; p = lambda u, v, z=zd: (*s.at(u, v), z); G = []; box = lambda a, b, w, h: G.append((beam_tris(p(*a), p(*b), h * IN, w * IN), STEEL)); rnd = lambda a, b, d: G.append((tube(p(*a), p(*b), d / 2 * IN, 12), STEEL))
        au, av = D['ahu'][0]; B = D['B'] + D.get('C', []); A = D['A']
        if s.two:
            vt, ve = av - .13, av - .09; right = max(B); left = [b for b in B if b is not right]
            box((au - .6, vt), (22.4, vt), 12, 12); box((22.4, vt), (min(left)[0] + .0, vt), 8, 8); rnd((au + .6, ve), (right[0], ve), 10)
            rows = [(b, ve if b is right else vt) for b in B]
        else:
            vt = av - .13; box((au + .5, vt), (11, vt), 12, 10); box((11, vt), (14.6, vt), 10, 10); box((14.6, vt), (24.7, vt), 10, 8); rnd((24.7, vt), (max(B)[0], vt), 10); rows = [(b, vt) for b in B]
        for (u, v), t in rows: rnd((u, t), (u, v), 8)
        for u, v in A:
            if s.two and u > 35: rnd((au, av), (au, v), 4); rnd((au, v), (u, v), 4)
            else: rnd((u, vt), (u, v), 4)
        G.append((box_tris(*(lambda r: (r[0], r[1], s.z0 + 92 * IN, r[2], r[3], zd + .1))(s.rect(au - .55, av - .55, au + .55, av + .55))), STEEL))      # supply plenum over the air handler
        end = 46.1 if s.two else 33.45; caps = []
        for k, (u, v) in enumerate(D['fan']): rnd((u, v), (end, v), 4); caps.append(v)
        rnd((30.5 if s.two else 18.9, 1.45), (end, 1.45), 4); caps.append(1.45)      # dryer
        G.append((tube(p(30.5 if s.two else 18.9, 1.45), p(30.5 if s.two else 18.9, .5), .051, 10), STEEL)); G.append((tube(p(30.5 if s.two else 18.9, .5), p(30.5 if s.two else 18.9, .5, s.z0 + .35), .051, 10), STEEL))
        s.sheet('hvac_rough', G, 'plans')
        x = s.at(end, 0)[0]
        for v in caps: s.B.e.append(dict(level=s.level, category='hvac_equipment', shape='box', c=(x + s.dx * .04, s.at(0, v)[1], zd), size=(.08, .16, .16), rot=0, color='#e4e4df', trust='plans'))
        down = lambda u, v, a, b, fx=None: s.item('hvac_equipment', (u - a / 24, v - b / 24, u + a / 24, v + b / 24), (zc - .036 - s.z0) / IN - .6, (zc - .036 - s.z0) / IN, None, fx)
        for k, a, b in (('A', 6, 6), ('B', 12, 12), ('C', 12, 8)):      # ceiling registers: a white frame with louvers
            for u, v in D.get(k, []):
                x0, y0, x1, y1 = s.rect(u - a / 24, v - b / 24, u + a / 24, v + b / 24); z = zc - .036; s.B.mesh(s.level, 'hvac_equipment', 'hf', [(box_tris(x0 - .025, y0 - .025, z - .008, x1 + .025, y1 + .025, z), WHITE), (np.concatenate([box_tris(x0, y, z - .012, x1, y + .012, z - .008) for y in np.arange(y0 + .01, y1 - .01, .03)]), (.62, .64, .66, 1))])
        for u, v in D['fan']: down(u, v, 11, 11, 'exhaust_fan')
        s.item('hvac_equipment', (au - .84, av - .67, au + .84, av + .67), 47, 92, None)      # on the platform over the water heater
        s.B.e[-1]['color'] = '#b8bcbf'; s.item('cabinets', (au - .95, av - .95, au + .95, av + .95), 45.5, 46.9, None)
        u, v = D['return'][0]; y = s.W.face(s.at(u, v + .3), 1, s.z0 + 88 * IN, .5); vf = abs(y[0][1] - s.y0) / FT if y else v + .13      # 12/A6.0 to A6.2: base, cabinet door to the water heater, rail, removable panel with the return grille
        q = lambda h0, h1, w, t, c: ((u - w, vf, u + w, vf + t), h0, h1, c); s.mesh('cabinets', [q(0, 5.5, 1.3, .06, WHITE), q(5.5, 48.5, 1.3, .05, WHITE), q(7, 47, 1.14, .065, (.80, .79, .753, 1)), q(48.5, 52, 1.3, .06, WHITE), ((u + .95, vf, u + .99, vf + .15), 34, 39, DARK)])
        s.mesh('hvac_equipment', [q(52, 83, 1.3, .05, WHITE)] + [q(h, h + .7, 1.12, .068, (.60, .62, .64, 1)) for h in np.arange(55, 80, 1.5)])
        u, v = D['stat'][0]; s.plate('hvac_equipment', u, v, 1 if s.two else 0, 48, .09, .025, .09, '#fafaf7')
        # refrigerant lines: M2.1 takes them from the air handler to the end wall and down to the condensers
        west, north = s.dx < 0, s.dy > 0; vr = ({(1, 1): 16, (1, 0): 11.4, (0, 1): 10.4, (0, 0): 10.2} if s.two else {(1, 1): 5.7, (1, 0): 7.5, (0, 1): 11.3, (0, 0): 9.2})[(int(west), int(north))]
        o = .35 * int(s.level[1]); z = zc + .40; e = end + .12; Q = [p(au + .3, av, s.z0 + 90 * IN), p(au + .3, av, z), p(au + .3, vr, z), p(e, vr, z), p(e, vr + o, z), p(e, vr + o, s.ground + .35)]
        s.sheet('hvac_rough', [(run([(a, b + .04, c) for a, b, c in Q], .016, 6), LINESET), (run([(a, b, c) for a, b, c in Q], .006, 5), (.72, .45, .20, 1))], 'assumed')

    # --- waste, vent and water
    def plumbing(s, D):
        first = s.level == 'L1'; zw = -.50 if first else s.z0 - .22; zc = s.z0 + s.hc; zv = zc + .12; W = D['waste']; p = lambda u, v, z: (*s.at(u, v), z); V, C, H = [], [], []
        # the plan's stack crosses into the tenant wall; every branch that starts at that wall is a fixture
        sv = max((a for a in W if min(a[1], a[3]) < -.3), key=lambda a: abs(a[1] - a[3])); G = []
        for a in W:
            if a is sv: continue
            d = math.dist(a[:2], a[2:]); r = .051 if min(a[1], a[3]) < 1.7 and d > 1.5 and abs(a[1] - a[3]) < .1 else .038; G.append((tube(p(a[0], a[1], zw), p(a[2], a[3], zw), r, 8), PVC))
        G.append((tube(p(sv[0], max(sv[1], sv[3]), zw), p(sv[0], -.33, zw), .051, 8), PVC))
        F = sorted({round(a[0], 2) for a in W if a is not sv and .0 < min(a[1], a[3]) < .46 and max(a[1], a[3]) < 1.1 and abs(a[0] - sv[0]) > .5 and abs(a[0] - a[2]) < .02} | {round(a[0 if a[1] < a[3] else 2], 2) for a in W if .4 < min(a[1], a[3]) < .47 and max(a[1], a[3]) < 1.1 and abs(a[0] - sv[0]) > .5 and abs((a[0] if a[1] < a[3] else a[2]) - sv[0]) > .05})
        F = [f for f in F if min(abs(f - sv[0]), 9) > .05]; kw = [a for a in W if max(a[1], a[3]) > 9.9]; sink = min(kw, key=lambda a: abs(a[0] - (20.8 if s.two else 11.0))); drain = max((a for a in kw if abs(a[0] - sink[0]) > 2), key=lambda a: max(a[1], a[3]))
        wc = min(F, key=lambda f: abs(f - ((35.4 if s.ada else 40.65) if s.two else (22.7 if s.ada else 27.94)))); wcs = [wc] + ([min(F, key=lambda f: abs(f - 10.92))] if s.two else [])
        for f in F:
            if f not in wcs: G.append((tube(p(f, .14, zw), p(f, .14, s.z0 + .45), .025, 8), PVC)); V.append((run([p(f, .14, s.z0 + .45), p(f, .14, zv)], .025, 6), PVC))
            else: G.append((tube(p(f, 1.2, zw), p(f, 1.2, s.z0 - .01), .051, 8), PVC)); V.append((run([p(f, .14, zw), p(f, .14, zv)], .025, 6), PVC))
        G.append((tube(p(sink[0], 10.1, zw), p(sink[0], 10.1, s.z0 + .45), .025, 8), PVC)); G.append((tube(p(drain[0], 10.55, zw), p(drain[0], 10.55, s.z0 + .02), .038, 8), PVC))
        uv = sv[0]; V.append((run([p(min(F + [uv]), .14, zv), p(max(F + [uv]), .14, zv)], .025, 6), PVC)); V.append((tube(p(uv, .14, zv), p(uv, -.33, zv), .025, 6), PVC))
        if first: s.sheet('under_slab_plumbing', G, 'plans', level='F0')
        else: s.sheet('plumbing_rough', G, 'plans')
        hu, hv = (31.95, 9.57) if s.two else (2.3, 9.3); zm = zc + .18; top = s.z0 + 31 * IN
        wet = [(f, .14, 21 if f not in wcs else 8, f not in wcs) for f in F]; ws = 29.4 if s.two else 16.5; wet.append((ws, .2, 40, True)); bar = sink[0] - .5; zl = -.45 if first else s.z0 - .12
        for k, (L, off) in enumerate(((C, 0), (H, .35))):
            o = 1 / 3 if k else -1 / 3; L.append(run([p(hu + o, hv, s.z0 + 38 * IN), p(hu + o, hv, zm), p(hu + o, 1.1 + off, zm)], .011, 6)); us = [hu] + [f for f, v, h, hot in wet if hot or not k]; L.append(tube(p(min(us), 1.1 + off, zm), p(max(us), 1.1 + off, zm), .011, 6))
            for f, v, h, hot in wet:
                if k and not hot: continue
                x = f + (.15 if k else -.15); L.append(run([p(x, 1.1 + off, zm), p(x, v, zm), p(x, v, s.z0 + h * IN)], .008, 6))
        for k, L in enumerate((C, H)):      # the island sink: down beside the water heater, across under the floor, up inside the half wall
            a = hu + (.45 if k else -.45); x = bar + (.15 if k else -.15); L.append(run([p(a, hv, top), p(a, hv, zl), p(a, 10.1 + .12 * k, zl), p(x, 10.1 + .12 * k, zl), p(x, 10.1, zl), p(x, 10.1, s.z0 + 21 * IN)], .008, 6))
        s.sheet('plumbing_rough', V, 'assumed'); s.sheet('plumbing_rough', [(t, COLD) for t in C] + [(t, HOT) for t in H], 'assumed')

    def mirrors(s):
        face = lambda m: next((abs(f[0][1] - s.y0) / FT for f in [s.W.face(s.at(m, .55), 1, s.z0 + 60 * IN, .3)] if f), WALL) + .008
        o = 12.47 if s.two else 0; h0 = 36 if s.level != 'L1' else 33.5; h1 = h0 + 4 + (48 if s.level == 'L3' else 54); W = WALL + .01
        c = (24.27 + 29.35) / 2 + o if s.ada else (21.22 + 26.55) / 2 + o
        for m, w in ((c, 4.0),) + (((14.4, 4.0),) if s.two else ()): s.item('mirrors', (m - w / 2, face(m), m + w / 2, face(m) + .02), h0 + 4.3, min(h1, 88), None, trust='plans'); s.B.e[-1]['color'] = '#a9b9c2'
        for m in ((22.72 + o if s.ada else 28.1 + o),) + ((10.85,) if s.two else ()): s.item('cabinets', (m - 1, W, m + 1, W + 1), 54, 84, (0, 1))      # cabinet over the toilet

def roof_at(T, x, y):
    """Top of the roof over a point."""
    a, b, c = T[:, 0], T[:, 1], T[:, 2]; d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1]); ok = np.abs(d) > 1e-9; a, b, c, d = a[ok], b[ok], c[ok], d[ok]
    u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / d; v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / d; m = (u > -1e-6) & (v > -1e-6) & (u + v < 1 + 1e-6)
    return float((u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2])[m].max()) if m.any() else None

def closet(B, w0, y0, y1, w, H=10.0, LOW=3.25):
    """The data and sprinkler closet under the first stair (1 and 2/A4.0, 1/A1.1): lap siding on its walls, its own sloping roof
    from a 3'-0" high end wall up to the flat part at the tall end, 5/4x4 trim at the corners and along the roof's edge, and the
    riser room door, hinged on the stair's foot side and swinging out into the breezeway. In feet; w0: the breezeway wall.
    The architect's 3D stair is steeper than the sheets' and on building 7 it lands 4 ft short of them, so the low end wall
    moves in until the roof clears the steps."""
    tr = sorted(((e['c'][1] - e['size'][2] / 2) / FT, (e['c'][2] - e['size'][1] / 2) / FT) for e in B.e if e['category'] == 'stairs' and e['size'][1] < .05 and e['size'][2] > .2 and e['c'][2] < 3.5)      # treads: (upper edge, underside)
    (ya, za), (yb, zb) = tr[0], tr[-1]; pitch = (za - zb) / (yb - ya); st = [e for e in B.e if 'stringer' in e.get('tags', ()) and e['c'][2] < 3.5]
    foot = max(e['c'][1] + e['size'][2] / 2 for e in st) / FT; low = min(e['c'][2] - e['size'][1] / 2 for e in st) / FT      # the stringers' lower edge runs from here up at the stair's pitch
    y1 = min(y1, foot - (LOW + .12 - low) / pitch)
    xo, xi, T, R = w0 + w, w0 + .03, .375, .15; yk = y0 + 1.45; top = lambda y: H if y <= yk else H - (H - LOW) * (y - yk) / (y1 - yk); W7, LAP = (.93, .94, .93, 1), (.80, .81, .80, 1)
    tags = ['Data and sprinkler closet under the stair', '1/A4.0']; kw = dict(trust='plans', tags=tags, color='#eef0ee')
    dl, dw, dh = y0 + 1.15, 36.25 / 12, 80.3 / 12; o0, o1, oh = dl - 1 / 12, dl + dw + 1 / 12, dh + 1 / 12      # the doorway, and the hole in the wall for its frame
    def cutz(P, z, s):
        q = []
        for (a, b), (c, d) in zip(P, P[1:] + P[:1]):
            if (b - z) * s >= 0: q.append((a, b))
            if (b - z) * (d - z) < 0: q.append((a + (c - a) * (z - b) / (d - b), z))
        return q
    def board(P, t0, t1): return prism([(xo + t1, y, z) for y, z in P], [(xo - t0, y, z) for y, z in P]) * FT
    def wall(y_a, y_b, z0, t):      # a piece of the long wall up to the roof, with its laps
        P = [(y_a, z0), (y_b, z0), (y_b, top(y_b) - R)] + ([(yk, H - R)] if y_a < yk < y_b else []) + [(y_a, top(y_a) - R)]; G = [(board(P, T, 0), W7)]; L = []
        for z in np.arange(.58, H, .583):
            q = cutz(cutz(P, z, 1), z + .03, -1)
            if len(q) > 2: L.append(board(q, 0, .02))
        B.mesh('EX', 'siding', 'hm', G + ([(np.concatenate(L), LAP)] if L else []), **kw)
    wall(o1, y1, 0, T)
    for y, h in ((y0 + T / 2, H - R), (y1 - T / 2, LOW - R)): B.box('EX', 'siding', xi * FT, (y - T / 2) * FT, 0, (xo - T) * FT, (y + T / 2) * FT, h * FT, trust='plans', color='#eef0ee')
    wall(y0, o0, 0, T); wall(o0, o1, oh, T)
    roof = lambda d0, d1, x0, x1: np.concatenate([prism([(x1, y, z) for y, z in q], [(x0, y, z) for y, z in q]) * FT for q in (
        [(y0 - .1, H - d1), (yk, H - d1), (yk, H - d0), (y0 - .1, H - d0)], [(yk, H - d1), (y1 + .1, top(y1 + .1) - d1), (y1 + .1, top(y1 + .1) - d0), (yk, H - d0)])])
    trim = [box_tris(xo - .02, a, 0, xo + .09, b, z) * FT for a, b, z in ((y0 - .09, y0 + .25, H - R), (y1 - .25, y1 + .09, LOW - R))] + [box_tris(xo - .27, a, 0, xo + .09, b, z) * FT for a, b, z in ((y0 - .09, y0 + .01, H - R), (y1 - .01, y1 + .09, LOW - R))]
    B.mesh('EX', 'exterior_trim', 'hm', [(roof(0, R, xi, xo + .02), WHITE), (roof(-.01, .30, xo + .02, xo + .12), WHITE), (np.concatenate(trim), WHITE)], trust='plans', color=PRIMED, tags=tags)
    # the leaf drawn closed, 3/8 in inside the wall's face; local x from the hinge to the latch, +z out; swing_deg turns it open
    L = 36 / 12; c = dl + dw / 2; th = .0445
    B.e.append(dict(level='L1', category='riser_door', shape='box', c=(xo * FT - .010 - th / 2, c * FT, (80 / 12 * FT - .012) / 2 + .012), size=(L * FT, 80 / 12 * FT - .012, th), rot=-90, key='riser', swing_deg=90, fixture='riser_door__36x80', trust='plans', tags=['Sprinkler riser room door', 'A5.5 d0']))
    B.e.append(dict(level='L1', category='riser_door', shape='box', c=((xo - T / 2) * FT, c * FT, (dh * FT + .06) / 2), size=(dw * FT + .12, dh * FT + .06, T * FT), rot=90, host='riser', fixture=f'door_frame__{round((dw * FT + .12) / .0254)}x{round((dh * FT + .06) / .0254)}ep', trust='plans', tags=['Sprinkler riser room door frame']))

def build(B, levels, width, depth, two, ada_units, unit_name, roof, walls):
    """Adds every apartment's systems, then the breezeway and the building's own mains."""
    L = (46.0 if two else 100 / 3) * FT; n = '2' if two else '1'; W = Walls(walls); miss = []
    for lv in (1, 2, 3):
        for hx in (0, 1):
            for hy in (0, 1):
                x0, dx = (L, -1) if hx == 0 else (width - L, 1); y0, dy = (depth / 2 - 4 * IN, -1) if hy == 0 else (depth / 2 + 4 * IN, 1); ada = unit_name(lv, x0 + dx * 2, y0 + dy * 2) in ada_units
                s = Mep(B, f'L{lv}', levels[lv][0], x0, dx, y0, dy, two, ada); s.hc = levels[lv][1] - levels[lv][0]; s.W, s.miss, s.ground = W, miss, levels[1][0]
                k = 'A' if ada else 'B' if lv == 1 else str(lv); e = DATA['e' + n + (k if n + k not in ('12', '13') else 'B')]; m = DATA['m' + n + k]; p = DATA['p' + n + (k if k != '3' else '2')]
                s.lights(e); s.devices(e); s.hvac(m); s.plumbing(p); s.mirrors()
    own = len(B.e); g = Mep(B, 'L1', 0, 0, 1, 0, 1, two, False); g.W, g.miss = W, miss; wf = width / FT; w0, w1 = (46., wf - 46.) if two else (100 / 3, wf - 100 / 3); mid = (w0 + w1) / 2
    PACK = [(box_tris(-.15, 0, -.11, .15, .13, .11), (.16, .16, .17, 1)), (box_tris(-.13, .02, -.125, .13, .12, -.11), GLOW)]; Y = depth / FT
    for lv in (1, 2, 3):
        g.level = f'L{lv}'; g.z0 = levels[lv][0]
        spots = [(w1, 41.6 if two else 43.0, 0, -1), (w1 if two else w0, 24.6, 0, -1 if two else 1), (w1, 7.4 if two else 6.3, 0, -1)]      # WP1 at 8 ft
        for x, y, ax, sg in spots:
            f = W.face(((x + sg * .25) * FT, y * FT), 0, g.z0 + 96 * IN, .4); p = f[0] if f else (x * FT, y * FT); g.hung('electrical_devices', PACK, (*p, g.z0 + 96 * IN), (sg, 0), 'WP1')
        f = W.face(((w1 - .25) * FT, 22.3 * FT), 0, g.z0 + 92 * IN, .4); p = f[0] if f else (w1 * FT, 22.3 * FT)
        g.hung('electrical_devices', [(box_tris(-.16, 0, -.06, .16, .06, .06), WHITE), (cylinder(-.11, .05, .045, .06, .12, 10), GLOW), (cylinder(.11, .05, .045, .06, .12, 10), GLOW)], (*p, g.z0 + 92 * IN), (-1, 0), 'X')
        if lv == 1:
            for y, sg in ((Y, 1), (0, -1)):
                for x in ((w0 - .5, w1 + .3) if two else (mid,)):
                    best = None
                    for h in ((84,) if two else (112, 106, 118, 124)):
                        f = W.face((x * FT, (y + sg * .3) * FT), 1, h * IN, .75)
                        if f: best = (f, h); break
                    if not best and not two: best = ((x * FT, (y - sg * 1.42) * FT), (0, sg)), 3.42 / IN      # on the band across the mouth of the breezeway
                    if best: g.lantern((*best[0][0], best[1] * IN), (0, sg), 'Q', 9, 17, 10)
                    else: miss.append(('L1', round(x, 1), round(y, 1), 'lantern Q'))
            for x, y, sg in ((wf, 40.7, 1), (wf, 6.3, 1), (0, 28.9, -1)): g.plate('electrical_trim', x + sg * .3, y, 0, 18, .09, .05, .13, reach=.5)
        if lv == 3:      # wall packs on the parking side
            for x in ((32.2, 68.2) if two else (32.2, 42.8)):
                f = W.face((x * FT, (Y + .3) * FT), 1, g.z0 + 84 * IN, .5)
                if f: g.hung('electrical_devices', PACK, (*f[0], g.z0 + 84 * IN), (0, 1), 'WP')
                else: miss.append(('L3', round(x, 1), round(Y, 1), 'WP'))
    closet(B, w0, *((13.62, 28.08, 3.85) if two else (13.46, 26.58, 3.72)))
    if two: B.box('EX', 'soffit', (w0 + .1) * FT, 5.7 * FT, levels[3][1], (w1 - .1) * FT, (Y - 5.7) * FT, levels[3][1] + .016, trust='plans', color='#d8d3c4', paint_color='#c2cdc5', tags=['Breezeway ceiling, floor 3'])
    # mains: sewer under the tenant wall with a stack in each half, water under the slab to risers at the water heaters, 3 in service to the riser closet
    p = lambda x, y, z: (x * FT, y * FT, z); c = Y / 2; stacks = (40.6, 87.7) if two else (17.3, 62.0); m = lambda cat, lvl, G, trust='plans': g.sheet(cat, G, trust, level=lvl)
    m('under_slab_plumbing', 'F0', [(tube(p(-3, c, -.75), p(wf + 3, c, -.75), .057, 10), PVC)] + [(tube(p(x, c, -.75), p(x, c, 0), .057, 10), PVC) for x in stacks + (-3, wf + 3)])
    yw = 16.9 if two else 17.6; xs, xr, ye = (53.0, 46.9, 19.5) if two else (40.3, 34.1, 20.1); rx = (16.1, 84.5) if two else (29.6, 45.7); ry = (13.8, 35.5)
    m('fire_line', 'F0', [(run([p(xs, Y + 4.3, -.9), p(xs, ye, -.9), p(xr, ye, -.9), p(xr, ye, 0)], .045, 10), (.78, .16, .14, 1))])
    R = [run([p(xr + .9, ye, 0), p(xr + .9, ye, -.45), p(xr + .9, yw, -.45)], .03), tube(p(.8, yw, -.45), p(wf - .8, yw, -.45), .03)]
    for x in rx: R += [tube(p(x, ry[0], -.45), p(x, ry[1], -.45), .025)] + [tube(p(x, y, -.45), p(x, y, 0), .02) for y in ry]
    m('under_slab_plumbing', 'F0', [(t, COLD) for t in R])
    for lv in (1, 2, 3):
        z0 = levels[lv][0] if lv > 1 else 0; z1 = levels[lv + 1][0] if lv < 3 else levels[3][1]; G = [(tube(p(x, c, z0), p(x, c, z1), .057, 10), PVC) for x in stacks] + [(tube(p(x - .5, c, z0), p(x - .5, c, z1), .045, 10), PVC) for x in stacks]
        if lv == 3: G += [(tube(p(x - .5, c, z1), p(x - .5, c, (roof_at(roof, x * FT, c * FT) or z1 + 2) + .30), .057, 10), PVC) for x in stacks]
        G += [(tube(p(x, y, z0), p(x, y, z1 if lv < 3 else z0 + 1), .02), COLD) for x in rx for y in ry]; m('plumbing_rough', f'L{lv}', G)
    red = (.78, .16, .14, 1); z = .75      # riser closet: service up, backflow preventer, domestic branch
    g.level, g.z0 = 'L1', 0; m('sprinkler_piping', 'L1', [(run([p(xr, ye, 0), p(xr, ye, z), p(xr, ye - 3.2, z), p(xr, ye - 3.2, 2.1)], .045, 10), red), (box_tris(*p(xr - .25, ye - 2.3, z - .10), *p(xr + .25, ye - .9, z + .16)), (.25, .42, .62, 1)), (run([p(xr, ye, .4), p(xr + .9, ye, .4), p(xr + .9, ye, 0)], .03), COLD)], 'plans')
    for x, sg in ((0, -1), (wf, 1)): g.plate('plumbing_fixtures', x + sg * .3, yw, 0, 18, .10, .08, .10, '#b5a070', reach=.5)
    for e in B.e[own:]: e['common'] = True
    return miss

def feeders(B, width, depth, two, meter_x, levels):
    """Feeder conduits from the meter bank to the first floor panels, and up from panel to panel. E4.1 sizes them; no sheet draws the route."""
    L = (46.0 if two else 100 / 3) * FT; G = []; c = depth / 2; n = '2' if two else '1'; U = {1: [], 2: [], 3: []}
    for hx in (0, 1):
        for hy in (0, 1):
            x0, dx = (L, -1) if hx == 0 else (width - L, 1); dy = 1 if hy else -1; u, v = DATA['e' + n + 'B']['panel'][0]; x, y = x0 + dx * (u + .15) * FT, c + dy * (4 * IN + v * FT); yy = c + dy * (.5 + .12 * hx)
            G.append((run([(meter_x, yy, 0), (meter_x, yy, -.6), (x, yy, -.6), (x, y, -.6), (x, y, 0)], .027), (.45, .46, .48, 1)))
            for lv in (1, 2, 3): U[lv] += [(tube((x, y + k, levels[lv][0]), (x, y + k, levels[lv][0] + 1.2 if k == .07 * (lv - 1) else levels[min(lv + 1, 3)][0]), .027), (.45, .46, .48, 1)) for k in (0, .07, .14) if k >= .07 * (lv - 1)]
    own = len(B.e); g = Mep(B, 'F0', 0, 0, 1, 0, 1, two, False); g.sheet('under_slab_electrical', G, 'assumed', level='F0')
    for lv in (1, 2, 3): g.sheet('electrical_rough', U[lv], 'assumed', level=f'L{lv}')
    for e in B.e[own:]: e['common'] = True
