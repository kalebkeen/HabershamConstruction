"""Sets each building's windows to its own sheets (construction set, 10.23.26), in the architect's model before it is read.

The architect's 3D files draw the same windows on every one of buildings 8 to 15: both windows of the west end, none on the
east end, and openings a few inches off the schedule. The sheets differ:
- End walls (floor plans A1.1 to A1.3 and side elevations A3.1, A3.3): building 8 has none on the east, 9 to 11 none on either
  end ("because of adjacent building, do not install windows on this side"), 12 to 15 both on both ends but for the first floor
  window behind the attached structure ("because of attached structure, do not install this window").
- Sizes (window schedule, A5.4): w1 3'-0" x 7'-0" (a 3056 double hung under a 15 in. transom), w2 2'-4" x 3'-0" casement at the
  first floor's ends, w3 3'-0" x 6'-0", w4 and w6 2'-4" x 5'-6", w5 3'-0" x 5'-6"; headers at 9'-1 1/4", 8'-2 3/4", 7'-2 3/4".
- Divided lites (A5.4 note): 4 over 4 on building 7, 2 over 2 on 8, 11, 14 and 15, 2 over 1 on 9, 10, 12 and 13.
"""
import re
import numpy as np
from meshout import box_tris

IN = .0254
LV = {'First Floor': 1, 'Second Floor': 2, 'Third Floor': 3}
HEIGHT = {(1, False): 84, (1, True): 36, (2, False): 72, (2, True): 66, (3, False): 66, (3, True): 66}      # (floor, end wall): inches
LITES = {'7': '4/4', '8': '2/2', '11': '2/2', '14': '2/2', '15': '2/2', '9': '2/1', '10': '2/1', '12': '2/1', '13': '2/1'}
# windows on the end walls: (west end, east end), each the floors with (north, south) windows
ALL, NONE, HALF = {1: 'NS', 2: 'NS', 3: 'NS'}, {}, {1: 'S', 2: 'NS', 3: 'NS'}
ENDS = {'8': (ALL, NONE), '9': (NONE, NONE), '10': (NONE, NONE), '11': (NONE, NONE), '12': (ALL, HALF), '13': (HALF, ALL), '14': (ALL, HALF), '15': (HALF, ALL)}


def bb(p):
    a = np.concatenate([np.asarray(t, float).reshape(-1, 3) for t in p['tris'].values()]); return a.min(0), a.max(0)


def number(name): return re.search(r'_(E?\d+)(_\w+Floor)?$', name).group(1)      # the opening a sill, header or window belongs to


def stretch(p, dz, edge=9 * IN):
    """Moves the bottom of a window by dz: its lowest and highest inches keep their shape, the rest between stretches."""
    a, b = bb(p); z0, z1 = a[2], b[2]
    f = lambda z: np.interp(z, [z0, z0 + edge, z1 - edge, z1], [z0 + dz, z0 + edge + dz, z1 - edge, z1])
    out = {}
    for m, t in p['tris'].items(): t = np.array(t, float); t[..., 2] = f(t[..., 2]); out[m] = t
    return dict(p, tris=out)


def apply(d, b):
    P = list(d['parts']); W = max(bb(p)[1][0] for p in P if p['group'] == 'First Floor' and p['name'].startswith('ExtWall')); D = 15.04
    is_end = lambda p: (lambda a, z: z[0] - a[0] < z[1] - a[1])(*bb(p)) and (bb(p)[1][0] < 1 or bb(p)[0][0] > W - 1)
    mirror = lambda p: dict(p, name=re.sub(r'_(\d+)(?=$|_\w+Floor$)', r'_E\1', p['name']), tris={m: (np.asarray(t, float) * [-1, 1, 1] + [W, 0, 0])[:, ::-1] for m, t in p['tris'].items()})
    if b in ENDS:
        west, east = ENDS[b]; keep, gone, new = [], [], []
        sills = {(p['group'], p['name'].split('_')[1]): p for p in P if p['name'].startswith('Sill_') and is_end(p)}
        ends = {}      # (floor, N or S): its sill, header and window, all of the west end
        for (g, n), s in sills.items():
            c = sum(bb(s)[0:2])[1] / 2; q = [p for p in P if p['group'] == g and (p['name'] == f'Header_{n}' or p['name'].startswith('Window') and p['name'].split('_')[-2] == n)]
            assert len(q) == 2 and bb(s)[1][0] < 1, (b, g, n, [p['name'] for p in q])
            ends[LV[g], 'N' if c > D / 2 else 'S'] = [s] + q
        assert len(ends) == 6, (b, list(ends))
        cut = {}
        for (lv, side), trio in ends.items():
            sa, sb = bb(trio[0]); g = trio[0]['group']
            if side in east.get(lv, ''): new += [mirror(p) for p in trio]; cut.setdefault(g, []).append((sa[1], sb[1]))
            if side not in west.get(lv, ''):      # a plain wall instead
                gone += [id(p) for p in trio]; top = bb(trio[1] if trio[1]['name'].startswith('Header') else trio[2])[1][2]
                skin = next(iter(trio[0]['tris'])); new.append(dict(trio[0], name=f'ExtWall_{side}W{lv}_{g.replace(" ", "")}', tris={skin: box_tris(*sa, sb[0], sb[1], top)}))
        for p in P:
            if id(p) in gone: continue
            a, z = bb(p); c = cut.get(p['group'], []) if p['name'].startswith('ExtWall') and a[0] > W - .5 else []
            c = [q for q in c if a[1] < q[1] - .01 and z[1] > q[0] + .01]
            if not c: keep.append(p); continue
            assert z[0] - a[0] < .3 and set(p['tris']) <= {'Stucco', 'LapSiding'}, (b, p['name'], a, z)
            y = a[1]; skin = next(iter(p['tris']))
            for k, (u, v) in enumerate(sorted(c) + [(z[1], None)]):
                if u - y > .01: keep.append(dict(p, name=p['name'].replace('ExtWall_', f'ExtWall_c{k}'), tris={skin: box_tris(a[0], y, a[2], z[0], u, z[2])}))
                y = v
        P = keep + new
    out = []; heads = {}
    for p in P:
        if p['group'] in LV and p['name'].startswith('Header_'): heads[p['group'], number(p['name'])] = bb(p)[0][2]
    for p in P:
        lv = LV.get(p['group']); n = p['name']
        if lv and n.startswith(('Sill_', 'Window')):
            end = is_end(p); a, z = bb(p); head = heads[p['group'], number(n)]; top = head - HEIGHT[lv, end] * IN
            if n.startswith('Sill_'):
                skin = next(iter(p['tris'])); p = dict(p, tris={skin: box_tris(*a, z[0], z[1], top)})
            else: old = float(n.split('_')[1].split('x')[1]) * IN; p = dict(stretch(p, old - HEIGHT[lv, end] * IN), lites=LITES[b] + (' casement' if lv == 1 and end else ' transom' if lv == 1 else ''))
        out.append(p)
    return dict(d, parts=out)
