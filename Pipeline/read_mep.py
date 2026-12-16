"""Measures the apartment MEP sheets of the combined bid set (07.24.26) and writes out/mep.json.

    py -3.12 -I read_mep.py <combined set.pdf> <out.json> [folder holding pymupdf]
Every position is (u, v) in feet in the unit's own frame (casework.py): u from the breezeway face, v from the tenant wall.
View names: 1 or 2 bedrooms, then A (accessible, floor 1), B (floor 1), 2 or 3 (floor).
"""
import collections, json, sys
if len(sys.argv) > 3: sys.path.insert(0, sys.argv[3])
import pymupdf

# view: sheet's 0-based page, words in the name of the plan drawn there, 1 when the plan is turned half round
E = {'2A': (416, 'FIRST FLOOR A', 1), '2B': (416, 'FIRST FLOOR B', 0), '22': (417, 'SECOND', 0), '23': (417, 'THIRD', 0), '1A': (427, 'FLOOR A', 1), '1B': (427, 'FLOOR B', 0)}
M = {'2A': (364, 'FIRST FLOOR A', 1), '2B': (364, 'FIRST FLOOR B', 0), '22': (364, 'SECOND', 0), '23': (364, 'THIRD', 0), '1A': (369, 'FLOOR A', 1), '1B': (369, 'FLOOR B', 0), '12': (369, 'SECOND', 0), '13': (369, 'THIRD', 0)}
P = {'2A': (522, 'FIRST FLOOR A', 1), '2B': (522, 'FIRST FLOOR B', 0), '22': (522, 'SECOND', 0), '1A': (529, 'FLOOR A', 1), '1B': (529, 'FLOOR B', 0), '12': (529, 'SECOND', 0)}

def page(doc, n, c={}):
    if n not in c:
        p = doc[n]; m = p.rotation_matrix; L = []
        for g in p.get_cdrawings():
            q = []
            for i in g['items']:
                if i[0] == 'l': q.append([i[1], i[2]])
                elif i[0] == 'c': q.append(list(i[1:5]))
                elif i[0] == 're': r = pymupdf.Rect(i[1]); q.append([r.tl, r.tr, r.br, r.bl, r.tl])
                elif i[0] == 'qu': r = pymupdf.Quad(i[1]); q.append([r.ul, r.ur, r.lr, r.ll, r.ul])
            L.append((g.get('layer') or '', g.get('color') or g.get('fill'), [[tuple(pymupdf.Point(a) * m) for a in s] for s in q]))
        c[n] = L
    return c[n]

def frame(D, key, flip):
    """Page points to unit feet, from the plan's grey wall lines (1/4 in = 1 ft: 18 points a foot)."""
    xs, ys = collections.Counter(), collections.Counter()
    for l, col, S in D:
        if key in l and l.endswith('A-BLDG') and col and abs(col[0] - .5) < .02:
            for s in S:
                for a, b in zip(s, s[1:]):
                    if abs(a[0] - b[0]) < .1 and abs(a[1] - b[1]) > 15: xs[round(a[0], 1)] += abs(a[1] - b[1])
                    if abs(a[1] - b[1]) < .1 and abs(a[0] - b[0]) > 15: ys[round(a[1], 1)] += abs(a[0] - b[0])
    X, Y = sorted(x for x, n in xs.items() if n > 200), sorted(y for y, n in ys.items() if n > 300)
    u0, v0, s = (X[-1] - .4, Y[-1], -1) if flip else (X[0] + .4, Y[0], 1)
    return lambda p: ((p[0] - u0) * s / 18, (p[1] - v0) * s / 18)

def clusters(D, T, L, layers, gap=.06):
    B = []
    for l, _, S in D:
        if l in layers:
            for s in S:
                q = [T(p) for p in s]; x = [p[0] for p in q]; y = [p[1] for p in q]
                if min(x) > -4 and max(x) < L + 5 and min(y) > -2 and max(y) < 27: B.append([min(x), min(y), max(x), max(y)])
    go = True
    while go:
        go = False; o = []
        for b in B:
            for q in o:
                if b[0] <= q[2] + gap and b[2] >= q[0] - gap and b[1] <= q[3] + gap and b[3] >= q[1] - gap:
                    q[:] = [min(q[0], b[0]), min(q[1], b[1]), max(q[2], b[2]), max(q[3], b[3])]; go = True; break
            else: o.append(b)
        B = o
    return [((b[0] + b[2]) / 2, (b[1] + b[3]) / 2, b[2] - b[0], b[3] - b[1]) for b in sorted(B)]

def electrical(D, T, L):
    """ax 0: on a wall that runs along v (the device faces along u); ax 1: on a wall that runs along u."""
    r = collections.defaultdict(list); n = lambda a, b, t=.05: abs(a - b) < t
    for u, v, w, h in clusters(D, T, L, {'E-LIGHT'}):
        k = 'C' if n(w, 2) else 'T' if w > 3.15 and h < 1.2 else 'H' if w > 3 else 'A' if n(w, .96) or n(h, .96) else 'L'
        if k == 'L' and n(v, 10.49) and u > 9 and u < (14 if L < 40 else 23): k = 'P'
        r[k].append((u, v))
    for u, v, w, h in clusters(D, T, L, {'E-Wall-Powr'}):
        if n(w, .75, .02) and n(h, .5, .02): r['outlet'].append((u, v, 0, 0))
        elif n(w, .5, .02) and n(h, .75, .02): r['outlet'].append((u, v, 1, 0))
        elif n(w, .70, .02) and n(h, .5, .02): r['outlet'].append((u, v, 0, 1))
        elif n(w, .5, .02) and n(h, .70, .02): r['outlet'].append((u, v, 1, 1))
        elif w > 1 and h < .8: r['outlet'].append((u + .2, v, 0, 0))                       # the communications outlet
        elif h > 1.3: r['panel'].append((u if w < .5 else 33.9, 6.73 if w < .5 else 5.6))      # electrical panel with the data panel beside it
    for u, v, w, h in clusters(D, T, L, {'E-POWER'}):
        if w > .7 and h > .7: continue                       # exhaust fans are on the HVAC sheets
        if n(w, .75) and n(h, .5, .015): r['outlet'].append((u, v, 1, 1))       # behind the bar
        elif n(w, .74) and n(h, .44): r['horn'].append((u, v))
        elif n(w, .74) and n(h, .68): r['horn'].append((u, v + .1)); r['switch'].append((u, v - .17, 0))
        elif n(h, .85): (r['tv'] if w < .55 else r['disc']).append((u, v))
        elif w < .3: continue                                # a figure beside a switch
        elif n(h, .34): r['switch'].append((u, v, 0))
        elif n(w, .34): r['switch'].append((u, v, 1))
        elif n(h, .53) and w > .7: r['switch'] += [(u - .2, v, 1), (u + .2, v, 1)]
        elif w < .55: r['switch'] += [(u, v - h / 2 + .17, 0), (u, v + h / 2 - .17, 0)]
        else: print('unread', round(u, 2), round(v, 2), round(w, 2), round(h, 2))
    for u, v, w, h in clusters(D, T, L, {'E-Powr-Devc'}): r['data'].append((u, v))
    for u, v, w, h in clusters(D, T, L, {'E-FIRE'}): r['smoke'].append((u, v))
    return r

def mechanical(D, T, L):
    r = collections.defaultdict(list); n = lambda a, b, t=.05: abs(a - b) < t
    for u, v, w, h in clusters(D, T, L, {'M-GRILLE', 'M-EQ', 'M-STAT'}):
        if w > 2: r['return'].append((u, v))
        elif n(w, 1.68): r['ahu'].append((u, v))
        elif n(w, 1.14): r['fan'].append((u, v))
        elif n(w, .6) and n(h, .6): r['stat'].append((u, v))
        elif w > 1.4 and h < .9: r['C' if h > .75 else 'B'].append((u, v))
        elif n(w, .69) or n(h, .69): r['A'].append((u, v))
    return r

def plumbing(D, T, L):
    S = []
    for l, _, Q in D:
        if l == 'P-SS':
            for s in Q:
                q = [T(p) for p in s]
                if len(q) == 2 and max(abs(q[0][0] - q[1][0]), abs(q[0][1] - q[1][1])) > .25 and all(-4 < a < L + 5 and -2 < b < 27 for a, b in q): S.append([*q[0], *q[1]])
    return dict(waste=S)

def main():
    doc = pymupdf.open(sys.argv[1]); out = {}
    for name, V, f in (('e', E, electrical), ('m', M, mechanical), ('p', P, plumbing)):
        for v, (n, key, flip) in V.items():
            D = page(doc, n); r = f(D, frame(D, key, flip), 46. if v[0] == '2' else 33.333)
            out[f'{name}{v}'] = {k: [[round(x, 3) for x in q] for q in a] for k, a in r.items()}
            print(name + v, {k: len(a) for k, a in r.items()})
    json.dump(out, open(sys.argv[2], 'w'), separators=(',', ':'))

main()
