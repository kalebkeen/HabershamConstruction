"""Walls, rooms and openings read out of the architect's model, one floor at a time.

The model's walls are solid extrusions on a square grid. Every wall, sill and header of a floor is
laid on the grid of all their edges; openings are the cells under a header. What is left is air:
the part reached from outside is exterior (the breezeway too), each enclosed part is a room.
"""
import collections
import numpy as np

def prism(part):
    """(top-view triangles, z0, z1) of an extruded part."""
    T = np.concatenate(list(part['tris'].values()))
    z0, z1 = T[:, :, 2].min(), T[:, :, 2].max()
    flat = T[np.all(np.abs(T[:, :, 2] - z0) < 1e-4, axis=1)][:, :, :2]
    zs = np.unique(T[:, :, 2].round(3))
    return flat, z0, z1, zs

def uniq(v, tol=0.004):
    v = np.sort(np.asarray(v)); out = [v[0]]
    for a in v[1:]:
        if a - out[-1] > tol: out.append(a)
    return np.array(out)

class Floor:
    def __init__(s, parts, level):
        s.level = level
        s.solids = []
        for p in parts:
            kind = p['name'].split('_')[0]
            f, z0, z1, zs = prism(p)
            s.solids.append((kind, f, z0, z1, p['name']))
        pts = np.concatenate([f.reshape(-1, 2) for _, f, *_ in s.solids])
        s.z0 = min(a[2] for a in s.solids); s.zt = max(a[3] for a in s.solids)
        s.ceil = min([a[3] for a in s.solids if a[0] == 'IntWall'] or [s.zt])
        s.xs = np.concatenate([[pts[:, 0].min() - 3], uniq(pts[:, 0]), [pts[:, 0].max() + 3]])
        s.ys = np.concatenate([[pts[:, 1].min() - 3], uniq(pts[:, 1]), [pts[:, 1].max() + 3]])
        s.cx = (s.xs[1:] + s.xs[:-1]) / 2; s.cy = (s.ys[1:] + s.ys[:-1]) / 2
        n, m = len(s.cx), len(s.cy)
        s.full = np.zeros((n, m), bool); s.kind = np.zeros((n, m), np.int8)   # kind 1 ExtWall, 2 IntWall, 3 opening
        s.sill = np.full((n, m), s.z0); s.head = np.full((n, m), np.inf)
        X, Y = np.meshgrid(s.cx, s.cy, indexing='ij')
        for kind, f, z0, z1, _ in s.solids:
            m_ = np.zeros((n, m), bool)
            for t in f:
                (ax, ay), (bx, by), (cx, cy) = t
                d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
                if abs(d) < 1e-9: continue
                a = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / d; b = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / d
                m_ |= (a > -1e-6) & (b > -1e-6) & (a + b < 1 + 1e-6)
            if kind == 'Sill': s.sill[m_] = np.maximum(s.sill[m_], z1); s.kind[m_ & ~s.full] = 3
            elif kind == 'Header': s.head[m_] = np.minimum(s.head[m_], z0); s.kind[m_ & ~s.full] = 3
            else:
                s.full |= m_; s.kind[m_] = 1 if kind == 'ExtWall' else 2
        s.doors = []; s.slivers = []
        s.close_gaps()
        s.mask = s.kind > 0
        s.label()

    def runs(s, line):
        out = []; i = 0
        while i < len(line):
            if line[i]:
                j = i
                while j + 1 < len(line) and line[j + 1]: j += 1
                out.append((i, j)); i = j + 1
            else: i += 1
        return out

    def close_gaps(s, lo=0.55, hi=1.3):
        """Doorways the model leaves as plain gaps between two wall ends in line with each other."""
        for axis in (0, 1):
            F = s.full | (s.kind == 3)
            F = F if axis == 0 else F.T
            A, B = (s.xs, s.ys) if axis == 0 else (s.ys, s.xs)
            n, m = F.shape
            def band(i, j):
                a = b = j
                while a > 0 and F[i, a - 1]: a -= 1
                while b < m - 1 and F[i, b + 1]: b += 1
                return a, b
            seen = set()
            for j in range(m):
                for a, b in s.runs(~F[:, j]):
                    if a == 0 or b == n - 1: continue
                    w = A[b + 1] - A[a]
                    if not 0.0 < w <= hi: continue
                    p, q = band(a - 1, j), band(b + 1, j)
                    c0, c1 = max(p[0], q[0]), min(p[1], q[1])
                    if (a, b, c0, c1) in seen or c1 < c0: continue
                    t = B[c1 + 1] - B[c0]
                    if not 0.07 <= t <= 0.26: continue
                    if F[a:b + 1, c0:c1 + 1].any(): continue
                    # open on both sides of the doorway
                    if c0 == 0 or c1 == m - 1 or (w >= lo and (F[a:b + 1, c0 - 1].any() or F[a:b + 1, c1 + 1].any())): continue
                    seen.add((a, b, c0, c1))
                    if w < lo:   # a sliver the model leaves open in a wall
                        s.slivers.append((axis, a, b, c0, c1, w)); continue
                    s.doors.append(dict(axis=axis, a0=A[a], a1=A[b + 1], b0=B[c0], b1=B[c1 + 1], cells=(a, b, c0, c1)))
        for axis, a, b, c, e, _ in s.slivers:
            if axis == 0: s.kind[a:b + 1, c:e + 1] = 1; s.full[a:b + 1, c:e + 1] = True
            else: s.kind[c:e + 1, a:b + 1] = 1; s.full[c:e + 1, a:b + 1] = True
        for d in s.doors:
            a, b, c, e = d['cells']
            if d['axis'] == 0: s.kind[a:b + 1, c:e + 1] = 4
            else: s.kind[c:e + 1, a:b + 1] = 4

    def label(s):
        n, m = s.mask.shape
        s.room = np.full((n, m), -1)
        k = 0
        for i in range(n):
            for j in range(m):
                if s.mask[i, j] or s.room[i, j] >= 0: continue
                st = [(i, j)]; s.room[i, j] = k
                while st:
                    x, y = st.pop()
                    for u, v in ((x+1, y), (x-1, y), (x, y+1), (x, y-1)):
                        if 0 <= u < n and 0 <= v < m and not s.mask[u, v] and s.room[u, v] < 0: s.room[u, v] = k; st.append((u, v))
                k += 1
        ar = np.outer(np.diff(s.xs), np.diff(s.ys))
        s.area = [float(ar[s.room == r].sum()) for r in range(k)]
        s.cent = [(float((ar * s.cx[:, None])[s.room == r].sum() / s.area[r]), float((ar * s.cy[None])[s.room == r].sum() / s.area[r])) for r in range(k)]

    def rects(s, M, long_first=None):
        """Greedy cover of a cell mask by rectangles (x0, y0, x1, y1), largest first."""
        M = M.copy(); out = []; dx, dy = np.diff(s.xs), np.diff(s.ys)
        while M.any():
            best = None
            for i, j in zip(*np.nonzero(M)):
                if (i > 0 and M[i-1, j]) and (j > 0 and M[i, j-1]): continue
                h = M.shape[1]; i2 = i
                while i2 < M.shape[0] and M[i2, j]:
                    k = j
                    while k < h and M[i2, k]: k += 1
                    h = k
                    a = (s.xs[i2+1] - s.xs[i]) * (s.ys[h] - s.ys[j])
                    if best is None or a > best[0]: best = (a, i, j, i2 + 1, h)
                    i2 += 1
            _, i, j, i2, h = best
            M[i:i2, j:h] = False
            out.append((s.xs[i], s.ys[j], s.xs[i2], s.ys[h]))
        return out

    def faces(s):
        """Vertical wall faces: (axis, sign, pos, a0, a1, z0, z1, room) merged along the wall.
        axis 0: the face looks along x (sign +1 east); a runs along the other axis."""
        out = []
        for axis in (0, 1):
            K = s.kind if axis == 0 else s.kind.T
            R = s.room if axis == 0 else s.room.T
            SL = s.sill if axis == 0 else s.sill.T
            HD = s.head if axis == 0 else s.head.T
            A, B = (s.xs, s.ys) if axis == 0 else (s.ys, s.xs)
            n, m = K.shape
            for i in range(n):
                for sg in (1, -1):
                    k = i + sg
                    if not 0 <= k < n: continue
                    cur = None
                    for j in range(m + 1):
                        key = None
                        if j < m and K[i, j] > 0 and K[k, j] == 0:
                            if K[i, j] in (1, 2): sp = ((s.z0, s.zt),)
                            elif K[i, j] == 3:
                                sp = (((s.z0, SL[i, j]),) if SL[i, j] > s.z0 + .02 else ()) + (((HD[i, j], s.zt),) if HD[i, j] < s.zt else ())
                            else: sp = ((s.z0 + s.door_h, s.zt),)
                            key = (int(R[k, j]), sp, int(K[i, j]))
                        if cur and cur[0] == key: cur[2] = B[j + 1]; continue
                        if cur and cur[0]:
                            for z0, z1 in cur[0][1]: out.append((axis, sg, A[i + 1] if sg > 0 else A[i], cur[1], cur[2], z0, z1, cur[0][0], cur[0][2]))
                        cur = [key, B[j], B[j + 1]] if key else None
        return out
    door_h = 2.05
