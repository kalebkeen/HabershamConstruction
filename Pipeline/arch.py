"""Turns one architect model (read_skp.py output) into element records in the building's own frame.

Model frame: meters, x along the long side, y across (up on the floor plan sheet), z up, 0 = first
floor unit slab. place() in build_model.py moves the records onto the site.
trust: 'model' = taken from the architect's SketchUp file, 'plans' = from the drawings, 'assumed' =
sized here because no sheet or submittal we have gives it.
"""
import math, re
import numpy as np
from walls import Floor, prism, uniq
from meshout import box_tris, beam_tris, components

LV = {'First Floor': 1, 'Second Floor': 2, 'Third Floor': 3}
WHITE, WOOD, PT = (1, 1, 1, 1), (.80, .66, .44, 1), (.62, .47, .30, 1)
COL = {'Stucco': WHITE, 'LapSiding': WHITE, 'Trim': WHITE, 'InteriorWall': WHITE, 'Roof_Shingle': (.40, .40, .41, 1), 'Concrete': (.74, .74, .72, 1),
       'Glass': (.30, .38, .44, .45), 'Sash': (.93, .93, .92, 1), 'Wood_PT': PT, 'Metal': (.09, .09, .10, 1), 'Floor': WOOD, 'Gravel': (.69, .66, .60, 1),
       'GarageDoor': (.92, .92, .91, 1), 'Door': (.36, .38, .39, 1), 'Condenser': (.67, .67, .66, 1), 'Porcelain': (.96, .96, .95, 1), 'Lawn': (.4, .5, .3, 1)}
from finishes import CHARLESTON_GREEN as STEEL_PAINT, rgb
PRIMED = '#d8d3c4'      # factory-primed fiber cement before field paint
SIDING_T, STUCCO_T, WRB_T, GYP = 0.018, 0.022, 0.004, 0.016

class Builder:
    def __init__(s, store): s.e = []; s.store = store
    def box(s, level, cat, x0, y0, z0, x1, y1, z1, rot=0, **k):
        s.e.append(dict(level=level, category=cat, shape='box', c=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2), size=(x1 - x0, z1 - z0, y1 - y0), rot=rot, **k))
    def panel(s, level, cat, axis, sg, pos, a0, a1, z0, z1, off, t, **k):
        """A sheet on a wall face: a0..a1 along the wall, standing off..off+t in front of it; local x runs along it."""
        m = pos + sg * (off + t / 2); a = (a0 + a1) / 2
        c = (m, a, (z0 + z1) / 2) if axis == 0 else (a, m, (z0 + z1) / 2)
        s.e.append(dict(level=level, category=cat, shape='box', c=c, size=(a1 - a0, z1 - z0, t), rot=90 if axis == 0 else 0, **k))
    def mesh(s, level, cat, kind, groups, uniform=False, salt='', **k):
        if uniform:      # drawn in a cube, so the viewer needs the real extents for clicks and walking
            a = np.concatenate([g[0] for g in groups]).reshape(-1, 3); d = a.max(0) - a.min(0); k['solid'] = [float(d[0]), float(d[2]), float(d[1])]
        n, c, z = s.store.add(kind, groups, uniform, salt)
        s.e.append(dict(level=level, category=cat, shape='box', c=tuple(c), size=(z[0], z[2], z[1]), rot=0, fixture=n, **k))

def groups_of(part, colors=COL): return [(t, colors.get(m, (.8, .8, .8, 1))) for m, t in part['tris'].items()]


def seat_windows(parts, W, D):
    """The architect's model sets each gable-end window inside out and one opening width along the wall from its
    rough opening (the Sill_ part under it), so the opening stood empty and the window straddled the bedroom wall.
    Mirrors those windows through the wall and centers them on their opening, standing as far into the room as the
    model's own long-wall windows do. Returns the parts, with fixed copies in place of the misplaced windows."""
    sills = [bb(p) for p in parts if p['name'].startswith('Sill_')]
    wins = [p for p in parts if p['name'].startswith('Window')]
    def geo(p):
        mn, mx = bb(p); ax = 0 if mx[0] - mn[0] < mx[1] - mn[1] else 1; al = 1 - ax
        inward = 1 if (mn[ax] + mx[ax]) / 2 < (W if ax == 0 else D) / 2 else -1
        return mn, mx, ax, al, inward
    def facing(w, s, ax, al): return abs((w[0][ax] + w[1][ax]) / 2 - (s[0][ax] + s[1][ax]) / 2) < .3 and s[1][al] - s[0][al] < s[1][ax] - s[0][ax] + 3
    seated, wrong = [], []
    for p in wins:
        mn, mx, ax, al, inward = geo(p); c = (mn[al] + mx[al]) / 2
        hit = [s for s in sills if (s[1][ax] - s[0][ax]) < .3 and facing((mn, mx), s, ax, al) and abs((s[0][al] + s[1][al]) / 2 - c) < .05]
        (seated if hit else wrong).append(p)
    if not wrong: return parts
    # how far the correctly set windows stand into the room past the rough opening's inner face
    proud = []
    for p in seated:
        mn, mx, ax, al, inward = geo(p)
        for s in sills:
            if s[1][ax] - s[0][ax] < .3 and facing((mn, mx), s, ax, al) and abs((s[0][al] + s[1][al]) / 2 - (mn[al] + mx[al]) / 2) < .05:
                proud.append((mx[ax] - s[1][ax]) if inward < 0 else (s[0][ax] - mn[ax]))
    room = float(np.median(proud)) if proud else .038
    taken = set()
    fixed = {}
    for p in wrong:
        mn, mx, ax, al, inward = geo(p); c = (mn[al] + mx[al]) / 2; span = mx[al] - mn[al]
        cand = [s for s in sills if s[1][ax] - s[0][ax] < .3 and facing((mn, mx), s, ax, al) and id(s) not in taken
                and abs((s[1][al] - s[0][al]) - (span - .216)) < .04 and abs(abs((s[0][al] + s[1][al]) / 2 - c) - (s[1][al] - s[0][al])) < .05]
        if len(cand) != 1: continue
        s = cand[0]; taken.add(id(s))
        sc = (s[0][al] + s[1][al]) / 2
        inner = s[1][ax] if inward < 0 else s[0][ax]       # the opening's room-side face
        face = inner - inward * room                          # where the window's room-side face goes
        mid = (mn[ax] + mx[ax]) / 2; depth = mx[ax] - mn[ax]
        target = face + inward * depth / 2                    # the window's new center through the wall
        def move(t):
            t = np.array(t, float); q = t.reshape(-1, 3)
            q[:, ax] = 2 * mid - q[:, ax]                     # inside out -> right way round
            q[:, ax] += target - mid
            q[:, al] += sc - c
            return t[:, ::-1] if t.ndim == 3 else t          # mirrored: keep the triangles facing out
        fixed[id(p)] = dict(p, tris={m: move(t) for m, t in p['tris'].items()})
    return [fixed.get(id(p), p) for p in parts]
def bb(part):
    a = np.concatenate([t.reshape(-1, 3) for t in part['tris'].values()]); return a.min(0), a.max(0)
def split(a0, a1, step):
    n = max(1, math.ceil((a1 - a0) / step - 1e-6)); return [(a0 + (a1 - a0) * i / n, a0 + (a1 - a0) * (i + 1) / n) for i in range(n)]

def plan_rects(part):
    """Rectangles covering a flat part's top view."""
    f, z0, z1, _ = prism(part)
    class G: pass
    g = G(); pts = f.reshape(-1, 2); g.xs, g.ys = uniq(pts[:, 0]), uniq(pts[:, 1])
    X, Y = np.meshgrid((g.xs[1:] + g.xs[:-1]) / 2, (g.ys[1:] + g.ys[:-1]) / 2, indexing='ij'); M = np.zeros(X.shape, bool)
    for (ax, ay), (bx, by), (cx, cy) in f:
        d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(d) < 1e-9: continue
        a = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / d; b = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / d
        M |= (a > -1e-6) & (b > -1e-6) & (a + b < 1 + 1e-6)
    return Floor.rects(g, M), z0, z1

def lap_gable(tris, out, pos0, exposure=0.127):
    """Lap boards over a triangular gable wall. tris: the wall's outer face; out: its outward y sign."""
    P = np.unique(np.round(tris.reshape(-1, 3), 4), axis=0); z0, z1 = P[:, 2].min(), P[:, 2].max()
    from math import ceil
    E = []
    for t in tris:
        for i in range(3): E.append((t[i], t[(i + 1) % 3]))
    def span(z):
        xs = [a[0] + (b[0] - a[0]) * (z - a[2]) / (b[2] - a[2]) for a, b in E if abs(b[2] - a[2]) > 1e-6 and min(a[2], b[2]) - 1e-9 <= z <= max(a[2], b[2]) + 1e-9]
        return (min(xs), max(xs)) if xs else None
    Q = []
    for k in range(ceil((z1 - z0) / exposure)):
        a, b = z0 + k * exposure, min(z0 + (k + 1) * exposure, z1); s0, s1 = span(a + 1e-4), span(b - 1e-4)
        if not s0 or not s1 or s0[1] - s0[0] < .03: continue
        yo, yi = pos0 + out * SIDING_T, pos0 + out * .006
        v = [(s0[0], yo, a), (s0[1], yo, a), (s1[1], yi, b), (s1[0], yi, b), (s0[0], pos0, a), (s0[1], pos0, a)]
        f = [(0, 1, 2), (0, 2, 3), (4, 5, 1), (4, 1, 0)]
        if out > 0: f = [(x, z, y) for x, y, z in f]
        Q += [[v[i] for i in t] for t in f]
    return np.array(Q, float)

def build(model, doors, store, appendage=None):
    """doors: {level: [doorways with swings]}; returns (records, info)."""
    s = Builder(store); parts = model['parts']; info = {'units': None, 'rooms': {}}
    body = [p for p in parts if p['group'] in LV]
    wallp = {lv: [p for p in body if LV[p['group']] == lv and re.match(r'(ExtWall|IntWall|Sill|Header)_', p['name'])] for lv in (1, 2, 3)}
    two_bed = max(bb(p)[1][0] for p in wallp[1]) > 26
    W = max(bb(p)[1][0] for p in wallp[1] if p['name'].startswith('ExtWall')); D = max(bb(p)[1][1] for p in wallp[1] if p['name'].startswith('ExtWall'))
    info.update(width=W, depth=D, two_bed=two_bed)
    seated = {}      # the model's misplaced gable-end windows, floor by floor (a window may only take an opening on its own floor)
    for g in LV:
        fl = [p for p in body if p['group'] == g]
        seated.update({id(p): q for p, q in zip(fl, seat_windows(fl, W, D)) if q is not p})
    body = [seated.get(id(p), p) for p in body]; info['seated'] = len(seated)
    for lv in (1, 2, 3):
        L = f'L{lv}'; F = Floor(wallp[lv], lv); F.door_h = 2.032; z0, zt = F.z0, F.zt
        # --- framing, with the openings' sills and headers
        for K, top in ((1, zt), (2, F.ceil), (4, F.ceil)):
            for x0, y0, x1, y1 in F.rects(F.kind == K):
                lz = z0 + F.door_h + .03 if K == 4 else z0
                horiz = (x1 - x0) >= (y1 - y0)
                for a, b in split(*((x0, x1) if horiz else (y0, y1)), 2.44):
                    r = (a, y0, lz, b, y1, top) if horiz else (x0, a, lz, x1, b, top)
                    s.box(L, 'wall_framing', *r, trust='model')
                    if K == 1 and b - a > .4:
                        g = .012; q = (a + g, y0 + g, lz + .05, b - g, y1 - g, top - .09) if horiz else (x0 + g, a + g, lz + .05, x1 - g, b - g, top - .09)
                        s.box(L, 'wall_insulation', *q, trust='plans')
        op = F.kind == 3
        for x0, y0, x1, y1 in F.rects(op):
            i, j = np.searchsorted(F.xs, (x0 + x1) / 2) - 1, np.searchsorted(F.ys, (y0 + y1) / 2) - 1
            if F.sill[i, j] > z0 + .02: s.box(L, 'wall_framing', x0, y0, z0, x1, y1, F.sill[i, j], trust='model')
            if F.head[i, j] < zt: s.box(L, 'wall_framing', x0, y0, F.head[i, j], x1, y1, zt, trust='model')
        # --- faces: exterior skins outside, gypsum board inside
        out_rooms = {0, int(F.room[-1, -1])}
        for i in range(F.room.shape[0]):
            for j in (0, F.room.shape[1] - 1): out_rooms.add(int(F.room[i, j]))
        # the breezeway is outdoors even where the first floor's end walls close it in
        ins = {}
        for r in range(len(F.area)):
            cells = np.argwhere(F.room == r); w = np.diff(F.xs)[np.unique(cells[:, 0])].sum(); h = np.diff(F.ys)[np.unique(cells[:, 1])].sum()
            if r in out_rooms or (F.area[r] > 30 and h > 12): continue
            if min(w, h) < .3: continue          # the plumbing chase between the tenant walls
            ins[r] = F.area[r]
        chase = {r for r in range(len(F.area)) if r not in ins and F.area[r] < 5 and r not in out_rooms}
        for axis, sg, pos, a0, a1, f0, f1, room, kind in F.faces():
            if room in chase: continue
            if room in ins:
                f1 = min(f1, F.ceil - GYP)
                if f1 - f0 < .02: continue
                for a, b in split(a0, a1, 3.66): s.panel(L, 'drywall', axis, sg, pos, a, b, f0, f1, 0, GYP, trust='plans')
            else:
                for a, b in split(a0, a1, 4.88): s.panel(L if False else 'EX', 'wrb', axis, sg, pos, a, b, f0, f1, 0, WRB_T, trust='plans', on=L)
                for a, b in split(a0, a1, 3.66):
                    if lv == 1: s.panel('EX', 'stucco', axis, sg, pos, a, b, f0, f1, WRB_T, STUCCO_T, trust='model', on=L)
                    else: s.panel('EX', 'siding', axis, sg, pos, a, b, f0, f1, WRB_T, SIDING_T, trust='model', on=L, color=PRIMED, **({'fixture': 'lap_siding'}))
        # --- jambs and heads of openings with the outdoors on both sides: the breezeway mouths
        for x0, y0, x1, y1 in F.rects(op):
            i, j = np.searchsorted(F.xs, (x0 + x1) / 2) - 1, np.searchsorted(F.ys, (y0 + y1) / 2) - 1
            at = lambda x, y: F.room[min(max(np.searchsorted(F.xs, x) - 1, 0), F.room.shape[0] - 1), min(max(np.searchsorted(F.ys, y) - 1, 0), F.room.shape[1] - 1)]
            kd = lambda x, y: F.kind[min(max(np.searchsorted(F.xs, x) - 1, 0), F.room.shape[0] - 1), min(max(np.searchsorted(F.ys, y) - 1, 0), F.room.shape[1] - 1)]
            xm, ym = (x0 + x1) / 2, (y0 + y1) / 2; h = F.head[i, j]; b0 = max(z0, F.sill[i, j])
            horiz = kd(x0 - .02, ym) == 1 or kd(x1 + .02, ym) == 1
            near = (at(xm, y0 - .03), at(xm, y1 + .03)) if horiz else (at(x0 - .03, ym), at(x1 + .03, ym))
            if h - b0 < 2.1 or any(q in ins for q in near): continue
            cat, t, k = ('stucco', STUCCO_T, {}) if lv == 1 else ('siding', SIDING_T, {'color': PRIMED}); g = WRB_T + t
            for ax, sg, pos, u, v in ((0, 1, x0, y0, y1), (0, -1, x1, y0, y1)) if horiz else ((1, 1, y0, x0, x1), (1, -1, y1, x0, x1)):
                if (kd(pos - sg * .02, ym) if ax == 0 else kd(xm, pos - sg * .02)) == 1: s.panel('EX', cat, ax, sg, pos, u - g, v + g, b0, h, 0, g, trust='plans', on=L, **k)
            q = (x0, y0 - g, x1, y1 + g) if horiz else (x0 - g, y0, x1 + g, y1); s.box('EX', cat, q[0], q[1], h - g, q[2], q[3], h, trust='plans', **k)
        # --- rooms: ceilings, floor finish, gypcrete
        rooms = []
        for r, ar in ins.items():
            carpet = 12 < ar < 14.5 or 2.6 < ar < 3.06        # bedrooms and walk-in closets, sheets A2.0 and A2.1
            rooms.append((F.cent[r], ar, carpet))
            M = F.room == r
            for x0, y0, x1, y1 in F.rects(M):
                n = max(1, round((y1 - y0) / .61))
                for k in range(n):
                    y = y0 + (k + .5) * (y1 - y0) / n; s.box(L, 'hat_channel', x0, y - .032, F.ceil - .019, x1, y + .032, F.ceil, trust='plans', tags=['ceiling'])
                s.box(L, 'drywall', x0, y0, F.ceil - .019 - GYP, x1, y1, F.ceil - .019, trust='plans', tags=['ceiling'])
                t = .011 if carpet else .006
                # inset only at edges that border a wall, not a seam between two rects of the same room's cover
                i0, i1 = np.searchsorted(F.xs, x0), np.searchsorted(F.xs, x1)
                j0, j1 = np.searchsorted(F.ys, y0), np.searchsorted(F.ys, y1)
                gx0 = 0.0 if i0 > 0 and M[i0 - 1, j0:j1].all() else .016
                gx1 = 0.0 if i1 < M.shape[0] and M[i1, j0:j1].all() else .016
                gy0 = 0.0 if j0 > 0 and M[i0:i1, j0 - 1].all() else .016
                gy1 = 0.0 if j1 < M.shape[1] and M[i0:i1, j1].all() else .016
                s.box(L, 'carpet' if carpet else 'floor_finish', x0 + gx0, y0 + gy0, z0, x1 - gx1, y1 - gy1, z0 + t, trust='plans')
        info['rooms'][lv] = rooms; info.setdefault('levels', {})[lv] = (z0, F.ceil)
        # --- interior and Building 7 entry doors at the model's doorways, hung as the plan shows
        ways = doors.get(lv, [])
        for d in ways:
            w, t = d['a1'] - d['a0'], d['b1'] - d['b0']; mid = (d['a0'] + d['a1']) / 2; bm = (d['b0'] + d['b1']) / 2
            if d['model'] and w > 1.3: continue       # french doors come with the model
            c = (mid, bm) if d['axis'] == 0 else (bm, mid)
            ii, jj = np.searchsorted(F.xs, c[0]) - 1, np.searchsorted(F.ys, c[1]) - 1
            side = [F.room[np.searchsorted(F.xs, q[0]) - 1, np.searchsorted(F.ys, q[1]) - 1] for q in (((c[0], d['b0'] - .03), (c[0], d['b1'] + .03)) if d['axis'] == 0 else ((d['b0'] - .03, c[1]), (d['b1'] + .03, c[1])))]
            entry = any(q not in ins for q in side)
            if not d['swing']: continue
            h = 2.032
            if d['model']: h = float(F.head[ii, jj] - z0) - .02
            hinge, sd, _ = d['swing']; sgn = -1 if sd == 0 else 1
            hx = d['a0'] if hinge == 0 else d['a1']; lw = w - .06; hb = d['b0'] if sd == 0 else d['b1']
            rot_frame = 0 if d['axis'] == 0 else 90
            hx += .03 if hinge == 0 else -.03
            ho = (hx, hb) if d['axis'] == 0 else (hb, hx)
            dirv = (0, sgn) if d['axis'] == 0 else (sgn, 0)
            lc = (ho[0] + dirv[0] * lw / 2, ho[1] + dirv[1] * lw / 2)
            cat = 'ext_unit_doors' if entry else 'interior_doors'; did = f'd{lv}_{len(s.e)}'
            s.e.append(dict(level=L, category=cat, shape='box', c=(*lc, z0 + h / 2 + .006), size=(lw, h - .012, .0445), rot=math.degrees(math.atan2(dirv[1], dirv[0])), key=did, trust='plans', tags=[] if d['model'] else ['height assumed 6\'-8"']))
            c_ = (1 if hinge == 0 else -1, 0) if d['axis'] == 0 else (0, 1 if hinge == 0 else -1); s.e[-1]['face'] = 'a' if c_[0] * dirv[1] - c_[1] * dirv[0] > 0 else 'b'      # which side of the leaf is outside once it is closed
            if entry:      # unit number beside the door, on the breezeway side
                o = 1 if side[1] not in ins else -1; al = (d['a1'] if hinge == 0 else d['a0'] - .5) + .25; fc = (d['b1'] if o > 0 else d['b0']) + o * (WRB_T + STUCCO_T + .014)
                s.e.append(dict(level='EX', category='unit_signage', shape='box', c=((al, fc) if d['axis'] == 0 else (fc, al)) + (z0 + 1.5,), size=(.2438, .1829, .0244), rot=rot_frame, facing=[0, -o if d['axis'] == 0 else o], sign_floor=lv, trust='assumed'))
            s.e.append(dict(level=L, category='door_frames', shape='box', c=(*c, z0 + (h + .06) / 2), size=(w + .12, h + .06, t + 2 * GYP + .01), rot=rot_frame, host=did, trust='plans'))
    # --- everything else the model names
    bal = {}
    for p in body:
        n, lv = p['name'], LV[p['group']]; L = f'L{lv}'; mn, mx = bb(p)
        if re.match(r'(ExtWall|IntWall|Sill|Header)_', n) or n.startswith('EntryDoor'): continue
        if n.startswith('Window'): s.mesh(L, 'windows', 'hg', groups_of(p), salt=p['lites'], lites=p['lites'], trust='model')
        elif n.startswith('FrenchDoor'): s.mesh(L, 'patio_doors', 'hg', groups_of(p), salt=model.get('bld', ''), trust='model')      # each building's own color outside
        elif n.startswith(('FloorPlate', 'BreezewayDeck')) or re.match(r'BalconySlab_\d+_', n) and 'Floor' in p['tris'] or ('Floor' in p['tris'] and n.startswith('BalconySlab')):
            inner = n.startswith('FloorPlate'); R, a, b = plan_rects(p)
            for x0, y0, x1, y1 in R:
                for u, v in split(y0, y1, 1.22):
                    s.box(L, 'floor_framing', x0, u, b - .038, x1, v, b - .019, trust='plans', tags=['deck'])
                    s.box(L, 'gypcrete', x0, u, b - .019, x1, v, b, trust='plans')
                lo, hi = a, b - .038
                for y in (split(y0, y1, 7.9) if inner else [(y0, y1)]):
                    along_y = (y[1] - y[0]) >= 1.8 and inner
                    A0, A1 = (x0, x1) if along_y else y; S0, S1 = y if along_y else (x0, x1)
                    if S1 - S0 < .5 or A1 - A0 < .1: continue
                    m = max(1, round((A1 - A0) / .61))
                    for k in range(m + 1):
                        q = min(max(A0 + (A1 - A0) * k / m, A0 + .05), A1 - .05)
                        T = web_truss(S1 - S0, hi - lo); s.store_truss(L, T, q, S0, lo, along_y)
        elif n.startswith('Slab_Breezeway') or n.startswith(('Forecourt_', 'PorchSlab')):
            R, a, b = plan_rects(p)
            for x0, y0, x1, y1 in R:
                for u, v in split(y0, y1, 4.6): s.box('F0', 'patio_slab', x0, u, b - .1016, x1, v, b, trust='model')
        elif n.startswith('Slab_L'):
            R, a, b = plan_rects(p)
            for x0, y0, x1, y1 in R:
                for u, v in split(x0, x1, 3.05):
                    for g, h in split(y0, y1, 5.1):
                        s.box('F0', 'slab', u, g, b - .1016, v, h, b, trust='model')
                        s.box('F0', 'vapor_barrier', u, g, b - .1082, v, h, b - .1022, trust='assumed')
                        s.box('F0', 'sub_base', u, g, b - .21, v, h, b - .1088, trust='assumed')
        elif n.startswith('Stair_'):
            T = {m: components(t) for m, t in p['tris'].items()}
            tr = sorted((np.array([q.reshape(-1, 3).min(0), q.reshape(-1, 3).max(0)]) for q in T.get('Wood_PT', []) if np.ptp(q.reshape(-1, 3)[:, 2]) < .25), key=lambda q: q[1][2])
            for lo, hi in zip(tr, tr[1:]):      # steel stairs with closed risers (A5.7)
                if not .1 < hi[1][2] - lo[1][2] < .3: continue
                d = hi.mean(0) - lo.mean(0); k = int(abs(d[1]) > abs(d[0])); e = hi[0 if d[k] > 0 else 1][k]; a, b = hi[0].copy(), hi[1].copy()
                a[k], b[k] = (e, e + .012) if d[k] > 0 else (e - .012, e); a[2], b[2] = lo[1][2], hi[0][2]
                if b[2] > a[2]: s.mesh('EX', 'stairs', 'hm', [(box_tris(*a, *b), rgb(STEEL_PAINT) + (1,))], trust='plans')
            for c in T.get('Wood_PT', []):
                a, b = c.reshape(-1, 3).min(0), c.reshape(-1, 3).max(0)
                if b[2] - a[2] < .25: s.mesh('EX', 'stairs', 'hm', [(box_tris(*a, *b), rgb(STEEL_PAINT) + (1,))], trust='plans')
                else: s.mesh('EX', 'stairs', 'hm', [(c, rgb(STEEL_PAINT) + (1,))], trust='plans', tags=['stringer'])
            if 'Metal' in T: s.mesh('EX', 'rails', 'hf', [(np.concatenate(T['Metal']), COL['Metal'])], trust='model', tags=['stair'])
        elif n == 'Baluster' or n.startswith('StairGuard'): bal.setdefault(lv, []).append(np.concatenate(list(p['tris'].values())))
        elif 'Rail' in n: s.mesh('EX', 'rails', 'hm', groups_of(p), trust='model', color=PRIMED)
        elif n.startswith('ForecourtWall'):
            s.box('EX', 'wrb', *(mn + [.02, .02, 0]), *(mx - [.02, .02, .02]), trust='assumed', color='#c9b48f'); s.box('EX', 'stucco', *mn, *mx, trust='model')
        elif n.startswith(('Bandboard', 'CornerBoard', 'Frieze', 'Mouth', 'BreezewayTrim', 'FloorBand', 'RecessBeam', 'BalconyHeader')):
            st = n.startswith('MouthHeader')
            s.mesh('EX', 'stucco' if st else 'exterior_trim', 'hm', groups_of(p), trust='model', **({} if st else {'color': PRIMED}))
        elif n.startswith(('Balcony', 'Bracket', 'Trellis', 'Grille', 'Louver', 'EntryBracket')):
            if n.startswith(('Bracket', 'EntryBracket', 'Trellis')) or 'Column' in n or 'Post' in n: s.mesh(L, 'balcony', 'hm', [(t, WHITE) for t, _ in groups_of(p)], trust='model', color=PRIMED)      # painted later (G1.1)
            else: s.mesh(L, 'balcony', 'hm', groups_of(p), trust='model')
        else: info.setdefault('skipped', set()).add(re.sub(r'\d+', '#', n))
    for lv, T in bal.items():      # one record for each side of the stair opening: walk mode takes a record's box as solid
        T = np.concatenate(T); a = T.reshape(-1, 3); mn, mx = a.min(0), a.max(0); side = {}
        parts_ = []      # a rail that turns the corner in one piece goes triangle by triangle
        for q in components(T):
            w = np.ptp(q.reshape(-1, 3), axis=0); parts_ += [t[None] for t in q] if min(w[0], w[1]) > .2 else [q]
        for q in parts_:
            b_ = q.reshape(-1, 3); lo, hi = b_.min(0), b_.max(0)
            dx, dy = hi[0] - lo[0], hi[1] - lo[1]; d = []      # a bar along x is on the s or n side, one along y on the w or e side
            if dx < dy + .1: d += [(hi[0] - mn[0], 'w'), (mx[0] - lo[0], 'e')]
            if dy < dx + .1: d += [(hi[1] - mn[1], 's'), (mx[1] - lo[1], 'n')]
            side.setdefault(min(d)[1], []).append(q)
        for q in side.values(): s.mesh('EX', 'rails', 'hf', [(np.concatenate(q), COL['Metal'])], trust='model', tags=['stair'])
    roof(s, [p for p in parts if p['group'] == 'Roof'], info)
    for p in parts:
        if p['group'] == 'Attic' and p['name'].startswith(('Breezeway', 'Recess')): s.mesh('EX', 'soffit', 'hm', groups_of(p), trust='model', color=PRIMED, paint_color='#c2cdc5')
        elif p['group'] == 'Attic' and p['name'].startswith('Ceiling'):
            for x0, y0, x1, y1 in plan_rects(p)[0]:
                for u, v in split(y0, y1, 2.5): s.box('EX', 'attic_insulation', x0 + .1, u + (.1 if u == y0 else 0), 9.28, x1 - .1, v - (.1 if v == y1 else 0), 9.62, trust='plans')
    footings(s, parts, W, D)
    return s.e, info

_T = {}
def web_truss(L, h):
    k = (round(L, 2), round(h, 2))
    if k not in _T:
        c = .038; w = .089; T = [box_tris(0, -w / 2, 0, L, w / 2, c), box_tris(0, -w / 2, h - c, L, w / 2, h), box_tris(0, -w / 2, c, c, w / 2, h - c), box_tris(L - c, -w / 2, c, L, w / 2, h - c)]
        n = max(2, round(L / .76)); p = L / n
        for i in range(n):
            T += [beam_tris((i * p, 0, c / 2), ((i + .5) * p, 0, h - c / 2), c, w), beam_tris(((i + .5) * p, 0, h - c / 2), ((i + 1) * p, 0, c / 2), c, w)]
        _T[k] = np.concatenate(T)
    return _T[k]

def _store_truss(s, level, T, q, S0, lo, along_y):
    """Every truss of one length is one model, turned to run along y or x."""
    n, c, z = s.store.add('hm', [(T, WOOD)])
    ctr = (q, S0 + c[0], lo + c[2]) if along_y else (S0 + c[0], q, lo + c[2])
    s.e.append(dict(level=level, category='floor_framing', shape='box', c=ctr, size=(z[0], z[2], z[1]), rot=90 if along_y else 0, fixture=n, trust='assumed', tags=['truss']))
Builder.store_truss = _store_truss

def roof(s, parts, info):
    slabs = []
    for p in parts:
        T = np.concatenate(list(p['tris'].values())); n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); n /= np.linalg.norm(n, axis=1)[:, None]
        if p['name'].startswith('Gable'):
            mn, mx = bb(p); out = 1 if (mn[1] + mx[1]) / 2 > info['depth'] / 2 else -1; ax = 1
            if mx[0] - mn[0] < 1: ax = 0; out = 1 if (mn[0] + mx[0]) / 2 > info['width'] / 2 else -1
            s.mesh('EX', 'roof_trusses', 'hm', [(T, WOOD)], trust='model', tags=['gable'])
            Q = T[(n[:, ax] * out) > .9]
            if ax == 0: Q = Q[:, :, [1, 0, 2]]
            pos = mx[ax] if out > 0 else mn[ax]; G = lap_gable(Q, out, pos + out * .004)
            if ax == 0: G = G[:, ::-1][:, :, [1, 0, 2]]
            s.mesh('EX', 'siding', 'hm', [(G, WHITE)], trust='model', color=PRIMED)
            continue
        shed = p['name'].startswith('BalconyShed')
        s.mesh('EX', 'roofing', 'hm', [(T, COL['Roof_Shingle'])], trust='model')
        for cat, dz, col in (('roof_underlayment', -.006, (.30, .31, .33, 1)), ('roof_decking', -.016, (.76, .62, .42, 1))):
            s.mesh('EX', cat, 'hm', [(T + [0, 0, dz], col)], trust='model')
        top, bot = T[n[:, 2] > .2], T[n[:, 2] < -.2]
        slabs.append((p['name'], top, bot, shed))
        if shed: info.setdefault('shed_bottoms', []).append(bot)
    def zat(tris, x, y):
        best = None
        for t in tris:
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = t; d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(d) < 1e-9: continue
            a = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / d; b = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / d
            if a >= -1e-6 and b >= -1e-6 and a + b <= 1 + 1e-6: best = max(best or -9, a * az + b * bz + (1 - a - b) * cz)
        return best
    main = np.concatenate([b for n, t, b, sh in slabs if not sh]); alltop = np.concatenate([t for n, t, b, sh in slabs])
    # eaves and rakes: outer edges of the roof planes
    for name, top, bot, shed in slabs:
        E = {}
        for t in top:
            for i in range(3):
                a, b = tuple(t[i].round(4)), tuple(t[(i + 1) % 3].round(4)); E.setdefault(frozenset((a, b)), []).append((a, b))
        for k, v in E.items():
            if len(v) != 1 or len(k) < 2: continue
            a, b = np.array(v[0][0]), np.array(v[0][1]); d = (b - a)[:2]; L = np.linalg.norm(d)
            if L < .2: continue
            o = np.array([d[1], -d[0]]) / L; m = (a + b)[:2] / 2 + o * .08      # faces wind counterclockwise from above, so outside is to the right
            if zat(alltop, *m) is not None and not shed: continue
            if shed:
                cy = m[1]; W_, D_ = info['width'], info['depth']
                if 0 < m[0] < W_ and 0 < m[1] < D_: continue
                if abs(d[0]) > abs(d[1]) and min(abs(a[1]), abs(a[1] - D_)) < .1: continue
            deep = .184 if shed else .281 * L / np.linalg.norm(b - a)      # the architect's main roof is a 10 in thick slab: the fascia covers its whole edge
            off = np.array([*(o * .0125), 0]); drop = np.array([0, 0, -.095 if shed else -.1435])
            s.mesh('EX', 'fascia', 'hm', [(beam_tris(a + off + drop, b + off + drop, deep, .019), WHITE)], trust='plans', color=PRIMED)
            if not shed: info.setdefault('edges', []).append((a, b, o))
            if abs(a[2] - b[2]) < .02:
                g0, g1 = a + [*(o * .10), -.06], b + [*(o * .10), -.06]
                s.mesh('EX', 'gutters', 'hf', [(half_pipe(g0, g1, .076), (.90, .90, .89, 1))], trust='plans')
                info.setdefault('eaves', []).append((name, g0.tolist(), g1.tolist()))
                if not shed:
                    inn = .50; c0, c1 = a[:2], b[:2] - o * inn; z = a[2] - .19
                    s.box('EX', 'soffit', min(c0[0], c1[0]), min(c0[1], c1[1]), z, max(c0[0], c1[0]), max(c0[1], c1[1]), z + .008, trust='plans', color=PRIMED)
    # trusses: the profile of the roof's underside at each station, with webs
    W_, D_ = info['width'], info['depth']
    xs_ridge = sorted({round(float(v), 2) for n, t, b, sh in slabs if not sh for v in t[:, :, 0].ravel()})
    areas = []
    half = {False: ((0, 10.16), (12.75, W_)), True: None}[info['two_bed']]
    if info['two_bed']: half = ((0, 10.5), (W_ - 10.5, W_))
    for x0, x1 in half: areas.append(('y', 0.0, D_, x0, x1))
    areas.append(('x', half[0][1] + .3, half[1][0] - .3, 0.2, D_ - .2))
    for run, r0, r1, s0, s1 in areas:
        st = np.arange(r0 + .15, r1 - .1, .61); chunk = []
        for i, r in enumerate(st):
            P = []
            for q in np.linspace(s0, s1, 41):
                z = zat(main, *((q, r) if run == 'y' else (r, q)))
                if z is not None: P.append((q, z - .02))
            P = [p for p in P if p[1] > 9.46]
            if len(P) < 6: continue
            chunk.append((r, P))
            if len(chunk) == 5 or i == len(st) - 1: emit_truss(s, run, chunk); chunk = []
        if chunk: emit_truss(s, run, chunk)

def emit_truss(s, run, chunk):
    T = []; base = 9.42
    for r, P in chunk:
        f = lambda q, z: (q, r, z) if run == 'y' else (r, q, z)
        pts = [P[0]]      # keep only the corners of the top chord
        for i in range(1, len(P) - 1):
            s1 = (P[i][1] - P[i-1][1]) / (P[i][0] - P[i-1][0]); s2 = (P[i+1][1] - P[i][1]) / (P[i+1][0] - P[i][0])
            if abs(s1 - s2) > .03: pts.append(P[i])
        pts.append(P[-1])
        T.append(beam_tris(f(P[0][0], base + .045), f(P[-1][0], base + .045), .089, .038))
        for a, b in zip(pts, pts[1:]): T.append(beam_tris(f(a[0], a[1] - .05), f(b[0], b[1] - .05), .089, .038))
        n = max(2, round((P[-1][0] - P[0][0]) / 1.7)); zs = lambda q: float(np.interp(q, [p[0] for p in P], [p[1] for p in P]))
        q = np.linspace(P[0][0], P[-1][0], n + 1)
        for a, b in zip(q, q[1:]):
            m = (a + b) / 2
            for u, v in (((a, base + .05), (m, zs(m) - .08)), ((m, zs(m) - .08), (b, base + .05))):
                if zs(m) - base > .35: T.append(beam_tris(f(*u), f(*v), .064, .038))
    s.mesh('EX', 'roof_trusses', 'hm', [(np.concatenate(T), WOOD)], trust='assumed', tags=['truss'])

def edge_soffits(s, info):
    """Closes what the flat eave soffits leave open, so no decking shows from below: the sloped overhangs at the gable ends, from
    the fascia back into the gable wall, and the few inches behind the eave fascia where the thick roof slab hangs below the
    flat soffit. Added last, so the soffits made before keep their numbers."""
    for a, b, o in info.get('edges', []):
        rake = abs(a[2] - b[2]) >= .02; i = np.array([*(-o * (.50 if rake else .14)), 0]); u, d = np.array([0, 0, -.274 if rake else -.189]), np.array([0, 0, -.282])
        s.mesh('EX', 'soffit', 'hm', [(hexa([a + d, b + d, b + i + d, a + i + d], [a + u, b + u, b + i + u, a + i + u]), WHITE)], trust='plans', color=PRIMED, tags=['Rake soffit' if rake else 'Eave soffit, behind the fascia'])
    for T in info.get('shed_bottoms', []):
        lo, hi = T - [0, 0, .026], T - [0, 0, .018]
        s.mesh('EX', 'soffit', 'hm', [(np.concatenate([lo, hi[:, ::-1]]), WHITE)], trust='assumed', color=PRIMED, tags=['Balcony roof soffit'])

def hexa(lo, hi):
    """A six-sided solid from its bottom and top outlines, its faces turned out."""
    v = np.array([*lo, *hi], float); q = [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    T = v[np.array([t for a, b, c, d in q for t in ((a, b, c), (a, c, d))])]; N = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
    f = (N * (T.mean(1) - v.mean(0))).sum(1) < 0; T[f] = T[f][:, ::-1]; return T

def half_pipe(a, b, r, n=8):
    a, b = np.asarray(a, float), np.asarray(b, float); d = b - a; d /= np.linalg.norm(d); o = np.array([d[1], -d[0], 0]); u = np.array([0, 0, 1.]); Q = []
    P = [o * r * math.cos(math.pi * k / n) - u * r * math.sin(math.pi * k / n) for k in range(n + 1)]
    for p, q in zip(P, P[1:]):
        f = [(a + p, b + p, b + q), (a + p, b + q, a + q)]
        Q += f + [(x, z, y) for x, y, z in f]
    for e in (a, b):
        for p, q in zip(P, P[1:]): Q += [(e, e + p, e + q), (e, e + q, e + p)]
    return np.array(Q)

def footings(s, parts, W, D):
    """Footings of sheets S1.2 and S1.3 (07.24.26): 2 ft wide under the outside walls and both sides of the breezeway, their bottom
    2 ft below the floor and their outer edge 8 in past the slab; the tenant wall's 2'-6" thickened slab; a spread footing at each end of the
    tenant wall (5 ft square on building 7, 4 ft on the others); and the forecourt walls' footings."""
    f = .3048; W_, D_ = W / f, D / f; two = W_ > 90; Q = []; o = 8 / 12; T, B, S = -1, -2, -.70
    P = [(0, 0), (33.333, 0), (33.333, 5.625), (46, 5.625), (46, D_ - 5.625), (33.333, D_ - 5.625), (33.333, D_), (0, D_)] if two else [(0, 0), (33.333, 0), (33.333, D_), (0, D_)]
    box = lambda x0, y0, x1, y1, z0, z1, tag, trust='plans': Q.append((min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1), z0, z1, tag, trust))
    for a, b in zip(P, P[1:] + P[:1]):
        d = (np.sign(b[0] - a[0]), np.sign(b[1] - a[1])); n = (d[1], -d[0])      # counterclockwise: n points out
        xs, ys = sorted((a[0], b[0])), sorted((a[1], b[1])); cut = a in ((33.333, 5.625), (33.333, D_ - 5.625)) or b in ((33.333, 5.625), (33.333, D_ - 5.625))
        for q0, q1 in split(*(xs if d[0] else ys), 10):
            for wo, wi, z0, z1, tag in ((o, 2 - o, B, T, 'Footing 2 ft wide, 1 ft thick'), (0, o, T, S, 'Slab edge turndown')):
                if d[0]: box(q0, a[1] + n[1] * wo, q1, a[1] - n[1] * wi, z0, z1, tag)
                else: box(a[0] + n[0] * wo, q0, a[0] - n[0] * wi, q1, z0, z1, tag)
    e = 46 if two else 33.333; k = 5. if two else 4.; c = D_ / 2
    for u0, u1 in split(k - o, e - k + o, 10): box(u0, c - 1.25, u1, c + 1.25, T, S, "Thickened slab 2'-6\" wide at the tenant wall")
    for x0 in (-o, e + o - k): box(x0, c - k / 2, x0 + k, c + k / 2, B - .002, T + .002, 'Spread footing F55, 5 ft square' if two else 'Spread footing F44, 4 ft square')
    for p in parts:
        if p['name'].startswith('ForecourtWall') and '_0' in p['name']:
            a, b = bb(p); cx, cy = (a[0] + b[0]) / 2 / f, (a[1] + b[1]) / 2 / f
            if b[0] - a[0] > b[1] - a[1]: box(a[0] / f - .6, cy - 1, b[0] / f + .6, cy + 1, B, T, 'Forecourt wall footing')
            else: box(cx - 1, max(a[1] / f, -5) if cy < 0 else D_ + o, cx + 1, -o if cy < 0 else min(b[1] / f, D_ + 5), B, T, 'Forecourt wall footing')
    for x0, y0, x1, y1, z0, z1, tag, trust in Q:
        for m in (0, 1):
            a, b = (x0, x1) if not m else (W_ - x1, W_ - x0); s.box('F0', 'footing', a * f, y0 * f, z0 * f, b * f, y1 * f, z1 * f, trust=trust, tags=[tag, 'S1.2, S1.3'])
    for y0, y1 in ((.2, 1.7), (D_ - 1.7, D_ - .2)): s.box('F0', 'footing', (33.333 if two else e) * f + .42, y0 * f, -1.35 * f, (W_ - (33.333 if two else e)) * f - .42, y1 * f, S * f, trust='plans', tags=["Breezeway slab turndown 1'-6\" wide", 'S1.2, S1.3'])
