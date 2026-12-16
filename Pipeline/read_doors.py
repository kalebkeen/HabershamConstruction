"""Door swings from the floor plan sheets (A1.1 to A1.3), matched to the doorways in the model.

Usage: py -3.12 read_doors.py <pymupdf folder> <plans.pdf> <skp pickles folder> <out.json>
Each plan door is a quarter-ish arc from the leaf's free edge to the far jamb. The sheet's offset is
found by voting: the shift that puts the most arcs on the model's doorways.
"""
import collections, glob, json, math, pickle, re, sys
sys.path.insert(0, sys.argv[1])
import numpy as np
import pymupdf
from walls import Floor

PT = 72 / 4 / 0.3048      # points per meter at 1/4" = 1'-0"
BLDGS = ['7', '8', '9', '10', '11', '12', '13', '14', '15']
MODEL = {'7': 'Building_7', '8': '8_11', '11': '8_11', '9': '9_10', '10': '9_10', '12': '12-13', '13': '12-13', '14': '14-15', '15': '14-15'}
GROUP = {1: 'First Floor', 2: 'Second Floor', 3: 'Third Floor'}

def wall_parts(d, level):
    return [p for p in d['parts'] if p['group'] == GROUP[level] and re.match(r'(ExtWall|IntWall|Sill|Header)_', p['name'])]

def arcs(page):
    """Swing arcs as (p, q) end points in meters, y up."""
    H = page.rect.height; out = []
    for g in page.get_drawings():
        cur = [i for i in g['items'] if i[0] == 'c']
        if not cur: continue
        chain = []
        for it in cur:
            a, b = (it[1].x / PT, (H - it[1].y) / PT), (it[4].x / PT, (H - it[4].y) / PT)
            if chain and math.dist(chain[-1], a) < 0.01: chain.append(b)
            else:
                if len(chain) > 1: out.append((chain[0], chain[-1], len(chain)))
                chain = [a, b]
        if len(chain) > 1: out.append((chain[0], chain[-1], len(chain)))
    return [(np.array(a), np.array(b)) for a, b, n in out if 0.25 < math.dist(a, b) < 1.4]

def doorway_swings(F):
    """Every way a door could hang in each doorway: (index, hinge, side, free jamb, opening width)."""
    out = []
    for k, d in enumerate(F.doorways):
        w = d['a1'] - d['a0']
        for hinge in (0, 1):
            for side in (0, 1):
                a_h, a_f = (d['a0'], d['a1']) if hinge == 0 else (d['a1'], d['a0'])
                b = d['b0'] if side == 0 else d['b1']
                h = (a_h, b) if d['axis'] == 0 else (b, a_h); f = (a_f, b) if d['axis'] == 0 else (b, a_f)
                out.append((k, hinge, side, np.array(h), np.array(f), w))
    return out

def entry_ways(F):
    """Doorways from the model's own door parts (an opening to the floor under a header)."""
    res = []
    for axis in (0, 1):
        K = F.kind if axis == 0 else F.kind.T; SL = F.sill if axis == 0 else F.sill.T
        A, B = (F.xs, F.ys) if axis == 0 else (F.ys, F.xs)
        op = (K == 3) & (SL <= F.z0 + .02); seen = np.zeros_like(op)
        for i in range(op.shape[0]):
            for j in range(op.shape[1]):
                if not op[i, j] or seen[i, j]: continue
                i2 = i
                while i2 + 1 < op.shape[0] and op[i2 + 1, j]: i2 += 1
                j2 = j
                while j2 + 1 < op.shape[1] and op[i, j2 + 1]: j2 += 1
                seen[i:i2 + 1, j:j2 + 1] = True
                w, t = A[i2 + 1] - A[i], B[j2 + 1] - B[j]
                if w > t: res.append(dict(axis=axis, a0=A[i], a1=A[i2 + 1], b0=B[j], b1=B[j2 + 1], model=True))
    return res

if __name__ == '__main__':
    doc = pymupdf.open(sys.argv[2]); out = {}
    for bi, b in enumerate(BLDGS):
        d = pickle.load(open([f for f in glob.glob(sys.argv[3] + '/*.pkl') if MODEL[b] in f][0], 'rb'))
        for lv in (1, 2, 3):
            F = Floor(wall_parts(d, lv), lv); F.doorways = F.doors + entry_ways(F)
            A = arcs(doc[9 * lv + bi]); W = doorway_swings(F)
            votes = collections.Counter()
            for p, q in A:
                for _, _, _, h, f, w in W:
                    for tip in (p, q):
                        s = tip - f; votes[(round(s[0] / .05), round(s[1] / .05))] += 1
            best = max(votes, key=lambda k: sum(votes[(k[0] + i, k[1] + j)] for i in (-1, 0, 1) for j in (-1, 0, 1)))
            s = np.array(best) * .05
            found = {}
            for p, q in A:
                for k, hinge, side, h, f, w in W:
                    for tip, free in ((p, q), (q, p)):
                        e = np.linalg.norm(tip - s - f)
                        o = free - s - h; r = np.linalg.norm(o)
                        ax = F.doorways[k]['axis']; out_ = (o[1] if ax == 0 else o[0]) * (-1 if side == 0 else 1)
                        if e < .2 and .55 * w < r < 1.2 * w and out_ > .2 * w:
                            if k not in found or e < found[k][0]: found[k] = (e, hinge, side, round(float(r), 3))
            L = []
            for k, dw in enumerate(F.doorways):
                r = {x: (round(float(v), 4) if x != 'axis' else v) for x, v in dw.items() if x in ('axis', 'a0', 'a1', 'b0', 'b1')}
                r['model'] = bool(dw.get('model')); r['swing'] = found[k][1:] if k in found else None
                L.append(r)
            out[f'{b}.L{lv}'] = {'shift': s.tolist(), 'doors': L}
            print(b, lv, 'arcs', len(A), 'doorways', len(L), 'with a swing', len(found), 'slivers', len(F.slivers), 'no swing:', [(x['axis'], x['a0'], x['b0'], round(x['a1'] - x['a0'], 2), x['model']) for x in L if not x['swing']][:14])
    json.dump(out, open(sys.argv[4], 'w'), indent=1)
