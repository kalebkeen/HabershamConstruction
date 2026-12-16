"""Cabinets, countertops, plumbing fixtures and appliances of one building, in the building frame.

Positions: measured from the line work of sheets A1.1 to A1.3 and A2.0/A2.1, in feet:
  u = from the breezeway face of a one-bedroom unit toward the outer end, v = from the tenant wall into the unit.
The two-bedroom unit is the same kitchen mirrored (u = 31.8 - u) and the same main bath 12.47 ft farther out.
Heights: interior elevations A6.0 to A6.2 of 07.24.26 (base 34.5 in, wall cabinets at 60 in; accessible units
32 in bases and wall cabinets at 48 in). Fixtures: Phase 2 fixture submittal of Nov 4, 2026. Appliance sizes: Phase 1 table.
"""
import math
import numpy as np
from meshout import box_tris

FT, IN = .3048, .0254
WHITE = (.95, .95, .94, 1); GREY = (.62, .63, .64, 1); DARK = (.12, .12, .13, 1); STEEL = (.66, .67, .68, 1); TILE = (.80, .82, .83, 1)
WALL, TOP = .30, 1.5            # gypsum face of the tenant wall (ft); counter thickness (in)

def holes(r, h):
    """Rectangle r without the rectangle h: four strips."""
    (a, b, c, d), (p, q, s, t) = r, h
    return [x for x in ((a, b, c, q), (a, t, c, d), (a, q, p, t), (s, q, c, t)) if x[2] - x[0] > .01 and x[3] - x[1] > .01]

def cylinder(cx, cy, r, z0, z1, n=20):
    a = [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]; T = []
    for p, q in zip(a, a[1:] + a[:1]):
        T += [((*p, z0), (*q, z0), (*q, z1)), ((*p, z0), (*q, z1), (*p, z1)), ((cx, cy, z1), (*p, z1), (*q, z1)), ((cx, cy, z0), (*q, z0), (*p, z0))]
    return np.array(T, float)

class Unit:
    def __init__(s, B, level, z0, x0, dx, y0, dy, two, ada):
        s.B, s.level, s.z0, s.x0, s.dx, s.y0, s.dy, s.two, s.ada = B, level, z0, x0, dx, y0, dy, two, ada
    def rect(s, u0, v0, u1, v1):
        x = sorted((s.x0 + s.dx * u0 * FT, s.x0 + s.dx * u1 * FT)); y = sorted((s.y0 + s.dy * v0 * FT, s.y0 + s.dy * v1 * FT)); return x[0], y[0], x[1], y[1]
    def item(s, cat, r, h0, h1, front, fixture=None, trust='plans'):
        """r: (u0, v0, u1, v1) ft; h0, h1 in above the floor; front: (du, dv) it faces, or None for a plain box."""
        x0, y0, x1, y1 = s.rect(*r); w, d, rot = x1 - x0, y1 - y0, 0
        if front:
            fx, fy = front[0] * s.dx, front[1] * s.dy; rot = math.degrees(math.atan2(fy, fx)) + 90
            if abs(fx) > .5: w, d = d, w
        e = dict(level=s.level, category=cat, shape='box', c=((x0 + x1) / 2, (y0 + y1) / 2, s.z0 + (h0 + h1) / 2 * IN), size=(w, (h1 - h0) * IN, d), rot=rot, trust=trust)
        if cat == 'cabinets' and front: fixture = 'cab_%s_%dx%dx%d' % ('b' if h0 == 0 else 'u', round(w / IN), round(h1 - h0), round(d / IN))      # a model of each size
        if fixture: e['fixture'] = fixture
        s.B.e.append(e)
    def hand(s, name, front):
        """The model with its plumbing on the tenant wall side: right as drawn, or the left-hand twin."""
        fx, fy, py = front * s.dx, 0, -s.dy      # seen from the front, its right side is toward +y of the building when it faces +x
        return name if py * fx > 0 else name + '_l'
    def mesh(s, cat, parts, kind='hf', trust='plans'):
        """parts: [((u0, v0, u1, v1) ft, h0 in, h1 in, color)]"""
        G = []
        for r, h0, h1, col in parts:
            x0, y0, x1, y1 = s.rect(*r); G.append((box_tris(x0, y0, s.z0 + h0 * IN, x1, y1, s.z0 + h1 * IN), col))
        s.B.mesh(s.level, cat, kind, G, trust=trust)

    def kitchen(s):
        m = (lambda r: (31.8 - r[2], r[1], 31.8 - r[0], r[3])) if s.two else (lambda r: r); L = 1 if s.two else -1      # L: toward the open side of the U
        h = 32 if s.ada else 34.5; t = h + TOP; w0, w1 = (48, 84) if s.ada else (60, 90); W = WALL
        base = lambda r, f: s.item('cabinets', m(r), 0, h, f); up = lambda r, f, a=w0: s.item('cabinets', m(r), a, w1, f)
        # the range wall
        base((7.02, W, 9, W + 2), (0, 1)); base((11.5, W, 12.75, W + 2), (0, 1))
        up((7.02, W, 9, W + 1), (0, 1)); up((11.5, W, 13.78, W + 1), (0, 1)); up((9, W, 11.5, W + 1), (0, 1), w1 - 18); up((4.2, W, 6.98, W + 1), (0, 1), w1 - (15 if s.ada else 21))
        s.item('appliances', m((5.73 - 1.25, W + .05, 5.73 + 1.25, W + 2.54)), 0, 66.125, (0, 1), 'refrigerator')
        s.item('appliances', m((9.005, W + .03, 11.495, W + 2.176)), 0, 36.25, (0, 1), 'range_ada' if s.ada else 'range')
        if not s.ada: s.item('appliances', m((9.005, W, 11.495, W + 15.75 / 12)), w1 - 18 - 16.4, w1 - 18.02, (0, 1), 'microwave')
        else: s.item('appliances', m((9, W, 11.5, W + 17.5 / 12)), w1 - 24.02, w1 - 18.02, (0, 1), 'range_hood')
        # the side wall
        for a, b in ((2.4, 5.1), (5.1, 7.9)): base((12.8, a, 14.8, b), (L, 0))
        for a, b in ((1.35, 3.8), (3.8, 6.2), (6.2, 8.63)): up((13.78, a, 14.8, b), (L, 0))
        # the bar: dishwasher, sink base, filler, and the half wall behind them
        s.item('appliances', m((7.47, 7.97, 9.45, 9.95)), 0, h - .1, (0, -1), 'dishwasher_ada' if s.ada else 'dishwasher')
        s.mesh('cabinets', [(m((7.42, 7.99, 7.47, 9.97)), 0, h, WHITE)]); base((9.5, 7.97, 12.5, 9.97), (0, -1)); s.mesh('cabinets', [(m((12.5, 7.98, 12.8, 9.97)), 0, h, (.478, .361, .243, 1))])
        s.mesh('cabinets', [(m((7.46, 9.97, 14.8, 10.27)), 0, h, WHITE)] + [(m((7.46, 10.27, 14.8, 10.275)), z, z + .25, GREY) for z in np.arange(5.5, h - 2, 6)])
        sink = (9.62, 8.17, 12.38, 9.48) if s.two and not s.ada else (9.75, 8.17, 12.25, 9.48)
        for r in [(6.99, W, 9, 2.43), (11.5, W, 14.8, 2.43), (12.67, 2.43, 14.8, 7.87)] + holes((7.38, 7.87, 14.8, 11.1), sink): s.item('countertops', m(r), h, t, None)
        s.item('plumbing_fixtures', m(sink), t - 9.2, t - .2, (0, -1), 'sink_kitchen')
        # tile between the counter and the wall cabinets (A6.0 to A6.2)
        s.item('backsplash', m((6.99, W, 14.8, W + .155)), t, w0, None); s.item('backsplash', m((14.645, W, 14.8, 8.63)), t, w0, None)

    def laundry(s):
        """Amana NTW4516FW and NED4655EW; Electrolux front loaders in the accessible units."""
        W = WALL + .05
        for a, n, w, h, d in ((15.4, 'washer', 27.5, 42, 27), (17.97, 'dryer', 29, 43.375, 27.75)):
            if s.ada: n, w, h, d = n + '_ada', 27, 38, 31.625
            c = a + 1.125 + (12.88 if s.two else 0); s.item('appliances', (c - w / 24, W, c + w / 24, W + d / 12), 0, h, (0, 1), n)

    def vanity(s, u0, u1, sink, split):
        W = WALL; h = 32 if s.level == 'L1' else 34.5; t = h + TOP      # 2'-10" on the first floor, 3'-0" above (A6.1, A6.2)
        for a, b in ((u0, split), (split, u1)):
            if b - a > .6: s.item('cabinets', (a, W, b, W + 2), 0, h, (0, 1))
        bowl = (sink - .75, .85, sink + .75, 1.85)
        for r in holes((u0 - .05, W, u1 + .05, 2.43), bowl): s.item('countertops', r, h, t, None)
        s.item('countertops', (u0 - .05, W, u1 + .05, W + .06), t, t + 4, None); s.item('plumbing_fixtures', bowl, t - 6.2, t - .2, (0, 1), 'sink_lav')

    def toilet(s, u): s.item('toilets', (u - .75, WALL + .04, u + .75, WALL + .04 + 28 / 12), 0, 30.1 if s.ada else 28.3, (0, 1), 'toilet_ada' if s.ada else 'toilet')

    def shower(s, u0, u1, v0, v1, ada=False):
        """Sterling Medley 72480100, or the roll-in 62070115; it opens toward the vanity."""
        s.item('tubs_showers', (u0, v0, u1, v1), 0, 76, (-1, 0), s.hand('shower_ada' if ada else 'shower', -1))

    def tub(s, u0, u1, v0, v1): s.item('tubs_showers', (u0, v0, u1, v1), 0, 75.5, (1, 0), s.hand('tub_shower', 1))      # Sterling Performa 2 71340122

    def water_heater(s, u, v): r = 11 / 12; s.item('water_heaters', (u - r, v - r, u + r, v + r), 0, 31.5, (0, 1), 'water_heater')      # Bradford White RE240L6

    def build(s):
        o = 12.47 if s.two else 0
        s.kitchen(); s.laundry()
        if s.ada: s.toilet(22.72 + o); s.vanity(24.27 + o, 29.35 + o, 25.82 + o, 27.3 + o); s.shower(29.92 + o, 32.95 + o, .74, 5.6, True)
        else: s.toilet(28.1 + o); s.vanity(21.22 + o, 26.55 + o, 25.1 + o, 23.65 + o); s.shower(29.78 + o, 32.97 + o, .9, 5.6)
        if s.two: s.toilet(10.85); s.vanity(12.45, 16.38, 13.89, 15.4); s.tub(6.14, 8.6, 1.03, 5.78); s.water_heater(31.95, 9.57)
        else: s.water_heater(2.3, 9.3)

def build(B, levels, width, depth, two, ada_units, unit_name):
    """Adds every apartment's casework. Units are 33'-4" or 46'-0" long, back to back with 8 in between."""
    L = (46.0 if two else 100 / 3) * FT
    for lv in (1, 2, 3):
        for hx in (0, 1):
            for hy in (0, 1):
                x0, dx = (L, -1) if hx == 0 else (width - L, 1); y0, dy = (depth / 2 - 4 * IN, -1) if hy == 0 else (depth / 2 + 4 * IN, 1)
                Unit(B, f'L{lv}', levels[lv][0], x0, dx, y0, dy, two, unit_name(lv, x0 + dx * 2, y0 + dy * 2) in ada_units).build()
