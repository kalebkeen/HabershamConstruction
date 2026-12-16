"""Small geometry helpers shared by the Habersham pipeline."""
import numpy as np

def area2(p):
    p = np.asarray(p, float); x, y = p[:, 0], p[:, 1]
    return float(np.dot(x, np.roll(y, -1)) - np.dot(y, np.roll(x, -1)))

def _cross(a, b, c): return (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])

def earcut(outer, holes=()):
    """Triangulate a simple polygon with holes. outer/holes: lists of (x, y, tag).
    Returns triples of tags."""
    def clean(l):
        l = [tuple(p) for p in l]
        return [p for i, p in enumerate(l) if abs(p[0]-l[i-1][0]) + abs(p[1]-l[i-1][1]) > 1e-9]
    o = clean(outer)
    if len(o) < 3: return []
    if area2([p[:2] for p in o]) < 0: o.reverse()
    hs = []
    for h in holes:
        h = clean(h)
        if len(h) < 3: continue
        if area2([p[:2] for p in h]) > 0: h.reverse()
        hs.append(h)
    hs.sort(key=lambda h: -max(p[0] for p in h))
    for k, h in enumerate(hs):
        segs = [(q[i], q[(i+1) % len(q)]) for q in [o] + hs[k:] for i in range(len(q))]
        best = None
        for hi, hp in enumerate(h):
            for oi, op in enumerate(o):
                d = (hp[0]-op[0])**2 + (hp[1]-op[1])**2
                if best and d >= best[0]: continue
                n = len(o); a, b = o[oi-1], o[(oi+1) % n]
                inside = (_cross(a, op, hp) > 1e-12 and _cross(op, b, hp) > 1e-12) if _cross(a, op, b) > 0 else not (_cross(a, op, hp) <= 1e-12 and _cross(op, b, hp) <= 1e-12)
                if not inside: continue
                ok = True
                for p, q in segs:
                    if p[:2] in (hp[:2], op[:2]) or q[:2] in (hp[:2], op[:2]): continue
                    if _cross(hp, op, p) * _cross(hp, op, q) <= 0 and _cross(p, q, hp) * _cross(p, q, op) <= 0: ok = False; break
                if ok: best = (d, hi, oi)
        if best is None: continue
        _, hi, oi = best
        o = o[:oi+1] + h[hi:] + h[:hi+1] + o[oi:]
    tris = []; idx = list(range(len(o))); eps = 1e-10; guard = 0
    while len(idx) > 3:
        cut = None; m = len(idx)
        for strict in (True, False):
            bestq = -1
            for k in range(m):
                a, b, c = o[idx[k-1]], o[idx[k]], o[idx[(k+1) % m]]
                cr = _cross(a, b, c)
                if cr <= eps:
                    if abs(cr) <= eps and not strict: cut = k; bestq = 9; break
                    continue
                bad = False
                for j in idx:
                    p = o[j]
                    if p[:2] in (a[:2], b[:2], c[:2]): continue
                    if _cross(a, b, p) >= -eps and _cross(b, c, p) >= -eps and _cross(c, a, p) >= -eps: bad = True; break
                if bad: continue
                l = max((a[0]-b[0])**2+(a[1]-b[1])**2, (c[0]-b[0])**2+(c[1]-b[1])**2, (a[0]-c[0])**2+(a[1]-c[1])**2)
                q = cr / l
                if q > bestq: bestq, cut = q, k
            if cut is not None: break
        if cut is None: break
        a, b, c = idx[cut-1], idx[cut], idx[(cut+1) % m]
        if abs(_cross(o[a], o[b], o[c])) > eps: tris.append((o[a][2], o[b][2], o[c][2]))
        idx.pop(cut)
    if len(idx) == 3: tris.append(tuple(o[i][2] for i in idx))
    return tris

def face_tris(outer, holes, normal):
    """Triangulate a planar 3D face; returns an (n,3,3) array wound to the normal."""
    n = np.asarray(normal, float); ax = int(np.argmax(np.abs(n)))
    u, v = [(1, 2), (2, 0), (0, 1)][ax]
    pts = []; loops = []
    for l in [outer] + list(holes):
        loops.append([(p[u], p[v], len(pts) + i) for i, p in enumerate(l)]); pts += list(l)
    t = earcut(loops[0], loops[1:])
    if not t: return np.zeros((0, 3, 3))
    T = np.array(pts, float)[np.array(t)]
    return T if n[ax] > 0 else T[:, ::-1]
