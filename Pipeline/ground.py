"""Civil drawing helpers and the ground surface.

World frame: meters east and north of state plane (2068300, 217150) ft, elevation above 10 ft.
"""
import math, os, pickle, re
import numpy as np
from scipy.interpolate import LinearNDInterpolator, NearestNDInterpolator
from geom import earcut
HERE = os.path.dirname(os.path.abspath(__file__))
F = .3048; DATUM = 10.
FFE = {'7': 22.00, '8': 21.30, '9': 21.70, '10': 21.30, '11': 20.80, '12': 19.80, '13': 20.00, '14': 20.50, '15': 21.35}
MFFE = {'M14': 20.46, 'M15': 20.66}
# South-west and south-east corners (for 7: model origin and +x end) from layer SITE-BLDG-LINE, feet
SW_SE = {'8': ((-379.79, -73.55), (-305.22, -64.10)), '9': ((-295.27, -62.84), (-220.70, -53.40)), '10': ((-210.75, -52.17), (-136.18, -42.73)),
         '11': ((-126.23, -41.50), (-51.66, -32.05)), '12': ((170.53, -63.24), (245.65, -65.86)), '13': ((305.62, -67.92), (380.74, -70.55)),
         '14': ((442.65, -64.74), (517.77, -67.36)), '15': ((577.74, -69.44), (652.86, -72.06)), '7': ((-514.88, -119.28), (-463.63, -32.83))}
SIDE = {'12': 1, '14': 1, '13': -1, '15': -1}      # side of the attached structure: +1 east, -1 west
DEPTH = 15.04

civil = pickle.load(open(HERE + '/out/civil_flat.pkl', 'rb')); O = np.array([2068300, 217150.])
def pts(p): a = np.array(p[2], float); return (a.reshape(-1, a.shape[-1])[:, :2] - O) * F
def ins(n): return [(pts(p)[0], p[3][1]) for p in civil if p[1] == 'insert' and p[3][0] == n and abs(pts(p)[0][0]) < 235 and -80 < pts(p)[0][1] < 80]
def hat(l, pat=None): return [pts(p) for p in civil if p[0] == l and p[1] == 'hatch' and (pat is None or p[3] == pat)]
def area(a): return abs(np.sum(a[:, 0] * np.roll(a[:, 1], -1) - a[:, 1] * np.roll(a[:, 0], -1))) / 2 / F / F      # sq ft

def dense(a, step=2.5):
    o = [a[0]]
    for p, q in zip(a, a[1:]):
        n = max(1, math.ceil(np.hypot(*(q - p)) / step)); o += [p + (q - p) * i / n for i in range(1, n + 1)]
    return np.array(o)

def contours(rx): return np.concatenate(contour_lines(rx))

def contour_lines(rx):
    o = []
    for p in civil:
        if re.match(rx, p[0]) and p[1] in ('line', 'closed'): d = dense(pts(p)); o.append(np.c_[d, np.full(len(d), (float(p[3]) - DATUM) * F)])
    return o

def surface(P):
    _, i = np.unique(np.round(P[:, :2], 1), axis=0, return_index=True); P = P[i]
    L, N = LinearNDInterpolator(P[:, :2], P[:, 2]), NearestNDInterpolator(P[:, :2], P[:, 2])
    def f(x, y): v = L(x, y); return np.where(np.isnan(v), N(x, y), v)
    return f

def inside(poly, x, y):
    r = np.zeros(np.shape(x), bool); j = len(poly) - 1
    for i in range(len(poly)):
        (xi, yi), (xj, yj) = poly[i], poly[j]
        if yi != yj: r ^= ((yi > y) != (yj > y)) & (x < (xj - xi) * (y - yi) / (yj - yi) + xi)
        j = i
    return r

LOTS = [pts(p) for p in civil if p[0] == 'V-PROP-LINE' and p[1] == 'closed']
def inlot(x, y): return np.any([inside(l, x, y) for l in LOTS], 0)

PLACE = {}
for _b, (_a, _c) in SW_SE.items():
    _a, _c = np.array(_a) * F, np.array(_c) * F; PLACE[_b] = (_a, math.atan2(*(_c - _a)[::-1]), float(np.hypot(*(_c - _a))), DEPTH)
def w2(b, x, y): o, t, *_ = PLACE[b]; return np.array([o[0] + x * math.cos(t) - y * math.sin(t), o[1] + x * math.sin(t) + y * math.cos(t)])
footp = {b: np.array([w2(b, *q) for q in ((0, 0), (L, 0), (L, D), (0, D))]) for b, (o, t, L, D) in PLACE.items()}
pads = [(footp[b], (FFE[b] - DATUM) * F, b) for b in PLACE]
for b, m in (('14', 'M14'), ('15', 'M15')):
    L = PLACE[b][2]; x0, x1 = (L, L + 7.31) if SIDE[b] > 0 else (-7.31, 0)
    pads.append((np.array([w2(b, *q) for q in ((x0, 7.63), (x1, 7.63), (x1, 14.34), (x0, 14.34))]), (MFFE[m] - DATUM) * F, m))

def nearest(p):
    """(distance, local x, local y, building) of the building whose outline is closest."""
    o_ = []
    for b, (o, t, L, D) in PLACE.items():
        q = np.array(p) - o; x, y = q[0] * math.cos(t) + q[1] * math.sin(t), -q[0] * math.sin(t) + q[1] * math.cos(t)
        o_.append((math.hypot(max(0, -x, x - L), max(0, -y, y - D)), x, y, b))
    return min(o_)

# --- existing and finished ground -----------------------------------------------------------------
EX = contours(r'GRAD-CONT-M...-EXST')
def stray(L):    # the survey surface leaves a few yard-long contour scraps feet off the ground around them
    if max(np.ptp(L[:, 0]), np.ptp(L[:, 1])) > 6: return False
    d = np.hypot(EX[:, 0] - L[0, 0], EX[:, 1] - L[0, 1]); m = EX[(d < 9) & (np.abs(EX[:, 2] - L[0, 2]) > .01), 2]
    return len(m) > 3 and abs(np.median(m) - L[0, 2]) > .6 and np.abs(m - L[0, 2]).min() > .5
SCRAPS = [L for L in contour_lines(r'GRAD-CONT-M...-EXST') if stray(L)]
if SCRAPS: EX = EX[~(np.hypot(*(EX[:, None, :2] - np.concatenate(SCRAPS)[None, :, :2]).transpose(2, 0, 1)).min(1) < .01)]
exist = surface(EX); DS = contours('GRAD-CONT-DESIGN')
out_ = EX[~inlot(EX[:, 0], EX[:, 1])]
edge = np.concatenate([dense(np.vstack([l, l[:1]]), 3.) for l in LOTS]); edge = np.c_[edge, exist(edge[:, 0], edge[:, 1])]
def near(A, B, d): return np.array([np.min(np.hypot(*(B[:, :2] - a[:2]).T)) < d for a in A])
ring = []
for poly, z, b in pads:      # ground 5 in below the floor along the walls
    for a, q in zip(poly, np.roll(poly, -1, 0)):
        d = (q - a) / np.hypot(*(q - a)); o = np.array([d[1], -d[0]]); ring += [(*(p + o * .9), z - .13) for p in dense(np.array([a, q]), 1.5)]
ring = np.array(ring)
GRATES = np.array([(x * F, y * F, (t - DATUM) * F) for x, y, t in ((-542.5, 10.5, 20.04), (-359, 21, 19.34), (-169.5, 44, 19.09))])      # new storm inlets, C300 and C310: the ground drains to their tops
GR = np.array([(g[0] + a, g[1] + b, g[2]) for g in GRATES for a in (-1.3, 0, 1.3) for b in (-1.3, 0, 1.3)])
final = surface(np.concatenate([out_, edge[~near(edge, DS, 3)], DS[~near(DS, ring, 1.6) & ~near(DS, GR, 1.5)], ring, GR]))
CELL = 1.2; X0, X1, Z0, Z1 = -205., 225., -62., 62.
nx, nz = int((X1 - X0) / CELL) + 1, int((Z1 - Z0) / CELL) + 1
gx, gz = X0 + CELL * np.arange(nx), Z0 + CELL * np.arange(nz); GX, GN = np.meshgrid(gx, -gz)
HE, HF = exist(GX, GN), final(GX, GN); LOTMASK = inlot(GX, GN)
HF = np.where(LOTMASK | near(np.c_[GX.ravel(), GN.ravel()], edge, 2.).reshape(GX.shape), HF, HE)
for poly, z, b in pads: HF[inside(poly, GX, GN)] = z - .23

def height(x, y, H=HF):
    u, v = np.clip((np.asarray(x) - X0) / CELL, 0, nx - 1.001), np.clip((-np.asarray(y) - Z0) / CELL, 0, nz - 1.001)
    j, i = u.astype(int), v.astype(int); u, v = u - j, v - i
    a, b, c, d = H[i, j], H[i, j + 1], H[i + 1, j + 1], H[i + 1, j]      # same diagonal as the drawn ground
    return np.where(u >= v, a + (b - a) * u + (c - b) * v, a + (c - d) * u + (d - a) * v)

def clip(a, box):
    for ax, v, s in ((0, box[0], 1), (0, box[1], -1), (1, box[2], 1), (1, box[3], -1)):
        o = []
        for p, q in zip(a, np.roll(a, -1, 0)):
            ip, iq = (p[ax] - v) * s >= 0, (q[ax] - v) * s >= 0
            if ip: o.append(p)
            if ip != iq: o.append(p + (q - p) * (v - p[ax]) / (q[ax] - p[ax]))
        if len(o) < 3: return None
        a = np.array(o)
    return a

def cut(a, n, c):
    """The part of a convex plan polygon where a . n >= c."""
    d = a @ n - c
    if (d >= -1e-9).all(): return a
    if (d <= 1e-9).all(): return None
    o = []
    for p, q, dp, dq in zip(a, np.roll(a, -1, 0), d, np.roll(d, -1)):
        if dp >= 0: o.append(p)
        if (dp > 0) != (dq > 0) and dp != dq: o.append(p + (q - p) * dp / (dp - dq))
    return np.array(o) if len(o) > 2 else None

def drape(poly, off, H=HF):
    """Triangles of a plan polygon laid on the ground, off above it. Cut along the ground's own triangles (same grid, same
    diagonal), so the sod, which lies only an inch lower, never pokes through between its corners."""
    poly = clip(np.asarray(poly, float), (X0 + .1, X1 - 2, -Z1 + 1, -Z0 - .1))
    if poly is None: return None
    k = [0]
    for i in range(1, len(poly)):
        if np.hypot(*(poly[i] - poly[k[-1]])) > .02: k.append(i)
    if np.hypot(*(poly[k[-1]] - poly[0])) < .02: k.pop()
    if len(k) < 3: return None
    poly = poly[k]; o = []; X, Y, G = np.array([1., 0]), np.array([0, 1.]), np.array([1., 1.])
    for t in np.array(earcut([(float(p[0]), float(p[1]), i) for i, p in enumerate(poly)])).reshape(-1, 3):
        t = poly[t]; j0, j1 = (int((v - X0) // CELL) for v in (t[:, 0].min(), t[:, 0].max()))
        for j in range(j0, j1 + 1):
            s = cut(t, X, X0 + j * CELL); s = None if s is None else cut(s, -X, -(X0 + (j + 1) * CELL))
            if s is None: continue
            i0, i1 = (int((-v - Z0) // CELL) for v in (s[:, 1].max(), s[:, 1].min()))
            for i in range(i0, i1 + 1):
                q = cut(s, -Y, Z0 + i * CELL); q = None if q is None else cut(q, Y, -(Z0 + (i + 1) * CELL))
                if q is None: continue
                d = X0 + j * CELL - (Z0 + i * CELL)      # the cell's diagonal: x - X0 - j = -y - Z0 - i, that is x + y = d
                for n, c in ((G, d), (-G, -d)):
                    w = cut(q, n, c)
                    if w is not None: o += [(w[0], w[k], w[k + 1]) for k in range(1, len(w) - 1)]
    if not o: return None
    A = np.array(o); cr = (A[:, 1, 0] - A[:, 0, 0]) * (A[:, 2, 1] - A[:, 0, 1]) - (A[:, 2, 0] - A[:, 0, 0]) * (A[:, 1, 1] - A[:, 0, 1])
    A = A[np.abs(cr) > 1e-7]; cr = cr[np.abs(cr) > 1e-7]; A[cr < 0] = A[cr < 0][:, ::-1]
    return np.dstack([A, height(A[..., 0], A[..., 1], H) + off])

def ribbon(a, w, off):
    a = dense(a, 1.2); Q = []
    for p, q in zip(a, a[1:]):
        d = (q - p) / max(1e-9, np.hypot(*(q - p))); n = np.array([-d[1], d[0]]) * w / 2
        v = [(*u, float(height(*u)) + off) for u in (p - n, q - n, q + n, p + n)]; Q += [(v[0], v[1], v[2]), (v[0], v[2], v[3])]
    return np.array(Q)
