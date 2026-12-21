"""Fire sprinklers of buildings 7 to 15. NO PHASE 2 SPRINKLER DRAWING EXISTS in the bid set or the construction set of 10.23.26
(A4.0 and A5.7 only say "see fire protection plan"; G1.0: NFPA 13R, monitored). Everything here is laid out from the Phase 1 shop
drawings by VSC Fire & Security (Submittals/Habersham 1/Unapproved/154000 Fire Sprinkler, job HR1195, December 2019), whose building 1
has the apartment of building 7 and building 5 that of buildings 8 to 15, fitted to the Phase 2 rooms, and is marked assumed.

As those drawings: concealed pipe above the ceiling, orange CPVC (1 in. branches, 1-1/2 in. mains, 2 in. risers); a 2 in. riser in each
breezeway wall, the far one fed by the 2 in. loop
sleeved under the breezeway slab, which A5.7 of the Phase 2 set does draw; recessed white residential pendents (Reliable F1Res,
R3516, 155 F) one to a room, 175 F in the water heater closet; a dry sidewall (R43211) on the outside wall over the patio or balcony door on floors 1 and 2; none
in the baths. 116 heads in building 7 and 92 in each of the others, the counts of the Phase 1 drawings.
Moved to suit Phase 2: the bedroom closets' heads follow the closets, and in building 7 the entry head goes to the laundry (the entry
alcove is outdoors now). When the Phase 2 shop drawings come, HEADS and the pipe runs below are what to change.
"""
import math
import numpy as np
from meshout import box_tris
from casework import cylinder
from mep import Mep, Walls, tube, run, FT, IN

CPVC, COPPER, RED, WHITE, CHROME = (.93, .47, .17, 1), (.72, .45, .20, 1), (.78, .16, .14, 1), (.95, .95, .94, 1), (.72, .73, .74, 1)
R1, R15, R2 = .0167, .0241, .0302      # outside radii of 1, 1-1/2 and 2 in. pipe, m
# apartment feet, u out from the breezeway wall, v out from the tenant wall: (u, v, branch it hangs on, what it covers)
HEADS = {False: [(4.4, 16.3, 'back', 'living'), (18.0, 16.3, 'back', 'living'), (30.3, 15.0, 'back', 'bedroom'), (6.6, 4.3, 'front', 'kitchen'), (17.4, 4.2, 'front', 'laundry'), (29.3, 9.3, 'front', 'closet'), (1.95, 9.3, 'main', 'water heater')],
         True: [(17.0, 15.2, 'back', 'living'), (28.1, 15.2, 'back', 'living'), (9.1, 11.7, 'back', 'bedroom 2'), (35.4, 13.0, 'back', 'main bedroom'), (3.8, 4.4, 'front', 'closet'), (19.6, 4.4, 'front', 'kitchen'), (30.6, 4.0, 'front', 'laundry'),
                (42.8, 9.0, 'front', 'closet'), (31.1, 8.9, 'front', 'water heater')]}
MAIN = {False: 1.98, True: .85}; BRANCH = {False: dict(front=4.2, back=16.3), True: dict(front=4.4, back=15.2)}; PATIO = {False: 14.7, True: 27.5}
RISER_U = .25      # in the breezeway wall


def head_parts(z, bulb):
    """A recessed pendent under a ceiling face at height z, around the origin."""
    c = lambda r, a, b, n=16: cylinder(0, 0, r, z + a, z + b, n)
    return [(np.concatenate([c(.0365, -.004, 0, 28), c(.026, -.010, -.004, 24)]), WHITE), (np.concatenate([c(.0095, -.020, -.010), box_tris(-.0125, -.002, z - .040, -.0095, .002, z - .014), box_tris(.0095, -.002, z - .040, .0125, .002, z - .014), box_tris(-.0125, -.002, z - .042, .0125, .002, z - .039), c(.0165, -.0445, -.0425, 20)]), WHITE), (c(.0022, -.039, -.018, 8), bulb)]


def hangers(P, r, step):
    """A strap loop every step meters along a square run."""
    G = []
    for a, b in zip(P, P[1:]):
        a, b = np.array(a, float), np.array(b, float); d = b - a; L = np.linalg.norm(d)
        if abs(d[2]) > .01 or L < .4: continue
        for k in range(1, int(L / step) + 1): q = a + d / L * (k * step - step / 2); h = (np.abs(d) > .01) * .011 + (np.abs(d) <= .01) * (r + .003); G.append(box_tris(*(q - [h[0], h[1], r + .003]), *(q + [h[0], h[1], r + .02])))
    return G


def apartment(s, two, top):
    zc = s.z0 + s.hc; zp = zc + (.045 if top else .38); p = lambda u, v, z=zp: (*s.at(u, v), z); um, B = MAIN[two], BRANCH[two]; pipe, strap = [], []
    def line(P, r, step): pipe.append(run(P, r, 10)); strap.extend(hangers(P, r, step))
    closets = [e for e in s.B.e if e['level'] == s.level and e['category'] == 'carpet' and 2.4 < e['size'][0] * e['size'][2] < 3.2]
    heads = []
    for u, v, b, room in HEADS[two]:
        if room == 'closet' and closets:      # the middle of the closet as built (the accessible apartments' differs)
            c = min(closets, key=lambda e: math.dist(e['c'][:2], s.at(u, v)))
            if math.dist(c['c'][:2], s.at(u, v)) < 2.2: u, v = abs(c['c'][0] - s.x0) / FT, abs(c['c'][1] - s.y0) / FT
        heads.append((u, v, b, room))
    line([p(um, -.34), p(um, B['back'])], R15, 2.13)
    for b, vb in B.items(): line([p(um, vb), p(max(u for u, v, q, _ in heads if q == b), vb)], R1, 1.83)
    for u, v, b, room in heads:
        if b != 'main' and abs(v - B[b]) > .12: line([p(u, B[b]), p(u, v)], R1, 1.83)
        z = zc - .036; pipe.append(tube(p(u, v), p(u, v, z), R1, 10)); hot = room == 'water heater'; x, y = s.at(u, v)
        s.B.mesh(s.level, 'sprinkler_heads', 'hf', [(t + [x, y, 0], c) for t, c in head_parts(z, (.95, .80, .15, 1) if hot else (.85, .12, .10, 1))], trust='assumed', tags=[f'{"175" if hot else "155"} F recessed pendent, {room}'])
    if s.level != 'L3':
        u = PATIO[two]; h = s.hc / IN - 2.5; x, y = s.at(u, 24.42); f = s.W.face((x, y + s.dy * .30), 1, s.z0 + h * IN, .65) or ((x, y), (0, s.dy)); (x, y), n = f[0][:2], f[1][1]; zs = s.z0 + h * IN
        line([p(u, B['back']), (x, y - n * .10, zp)], R1, 1.83); pipe.append(run([(x, y - n * .10, zp), (x, y - n * .10, zs), (x, y, zs)], R1, 10))
        q = lambda r, a, b, k=20: tube((x, y + n * a, zs), (x, y + n * b, zs), r, k)
        s.B.mesh(s.level, 'sprinkler_heads', 'hf', [(np.concatenate([q(.0365, 0, .005, 28), q(.012, .005, .040), q(.0165, .066, .068), box_tris(x - .0135, min(y + n * .04, y + n * .067), zs - .002, x - .0105, max(y + n * .04, y + n * .067), zs + .002), box_tris(x + .0105, min(y + n * .04, y + n * .067), zs - .002, x + .0135, max(y + n * .04, y + n * .067), zs + .002),
                                                                                 box_tris(x - .016, min(y + n * .045, y + n * .068), zs + .010, x + .016, max(y + n * .045, y + n * .068), zs + .012)]), WHITE), (q(.0022, .042, .066, 8), (.85, .12, .10, 1))], trust='assumed', tags=['155 F dry sidewall over the patio door' if s.level == 'L1' else '155 F dry sidewall over the balcony door'])
    s.sheet('sprinkler_piping', [(np.concatenate(pipe), CPVC)] + ([(np.concatenate(strap), CHROME)] if strap else []), 'assumed')


def build(B, levels, width, depth, two, walls, fdc=None):
    """fdc: the fire department connection's place on the wall, building meters (x, y), or None."""
    L = (46.0 if two else 100 / 3) * FT; W = Walls(walls); units = []
    for lv in (1, 2, 3):
        for hx in (0, 1):
            for hy in (0, 1):
                x0, dx = (L, -1) if hx == 0 else (width - L, 1); y0, dy = (depth / 2 - 4 * IN, -1) if hy == 0 else (depth / 2 + 4 * IN, 1)
                s = Mep(B, f'L{lv}', levels[lv][0], x0, dx, y0, dy, two, False); s.hc = levels[lv][1] - levels[lv][0]; s.W, s.miss = W, []; apartment(s, two, lv == 3)
    own = len(B.e); g = Mep(B, 'L1', 0, 0, 1, 0, 1, two, False); wf = width / FT; w0, w1 = (46., wf - 46.) if two else (100 / 3, wf - 100 / 3); xr, ye = (46.9, 19.5) if two else (34.1, 20.1); yr = ye - 3.2
    p = lambda x, y, z: (x * FT, y * FT, z); um = MAIN[two]; west, east = w0 - RISER_U, w1 + RISER_U; yl = 23.55 if two else 23.39      # the loop's place, A5.7
    for lv in (1, 2, 3):      # the two risers and, on each floor, the feed to the mains of both halves
        zp = levels[lv][1] + (.045 if lv == 3 else .38); z0 = 0 if lv == 1 else levels[lv - 1][1] + .38; G = []
        if lv == 1: G += [run([p(xr, yr, 2.1), p(xr, yr, 2.35), p(west, yr, 2.35), p(west, yr, zp)], R2, 10), tube(p(east, yl, 0), p(east, yl, zp), R2, 10)]
        else: G += [tube(p(x, y, z0), p(x, y, zp), R2, 10) for x, y in ((west, yr), (east, yl))]
        G += [tube(p(west, yr, zp), p(w0 - um, yr, zp), R15, 10), tube(p(east, yl, zp), p(w1 + um, yl, zp), R15, 10)]
        g.sheet('sprinkler_piping', [(np.concatenate(G), CPVC)], 'assumed', level=f'L{lv}')
    # in the riser closet: flow switch, test and drain, gauge; the loop's take-off
    rx, ry = xr * FT, yr * FT
    T = [(run([p(xr, yr, .9), p(xr + .45, yr, .9), p(xr + .45, yl, .9), p(xr + .45, yl, 0)], R2, 10), COPPER), (box_tris(rx - .055, ry - .11, 1.45, rx + .055, ry - .03, 1.57), RED), (np.concatenate([cylinder(rx, ry, .046, z, z + .05, 14) for z in (1.30, 1.62)]), RED),
         (tube((rx - .03, ry, 1.75), (rx - .16, ry, 1.75), .0133, 8), CPVC), (tube((rx - .16, ry, 1.75), (rx - .16, ry, .15), .0133, 8), CPVC), (tube((rx, ry - .03, 1.88), (rx, ry - .075, 1.88), .038, 16), (.90, .90, .88, 1))]
    g.sheet('sprinkler_piping', T, 'assumed', level='L1', tags=['Riser: flow switch, test and drain, gauge'])
    # A5.7: 2 in. copper in a 3 in. sleeve under the breezeway slab for the loop, and four 2 in. CPVC sleeves for future data beside it
    zl = -.38; loop = [(run([p(xr + .45, yl, .02), p(xr + .45, yl, zl), p(east, yl, zl), p(east, yl, .02)], R2, 10), COPPER), (tube(p(xr + .7, yl, zl), p(east - .25, yl, zl), .0445, 12), (.93, .93, .90, 1))]
    g.sheet('sprinkler_loops', loop, 'plans', level='F0', tags=['2 in. copper sprinkler loop in a 3 in. sleeve, A5.7'])
    bend = lambda x, y, s: [p(x, y, .12), p(x, y, zl + .30), p(x + s * .30, y, zl + .09), p(x + s * .98, y, zl)]      # long sweep
    G = [run(bend(w0 + 1.6, yl + k * .5, 1) + bend(w1 - .5, yl + k * .5, -1)[::-1], R2, 10) for k in (1, 2, 3, 4)]
    g.sheet('data_sleeves', [(np.concatenate(G), CPVC)], 'plans', level='F0', tags=['Four 2 in. CPVC sleeves for future data, A5.7'])
    if fdc:      # 1-1/2 in. line from the nearest main to the connection on the wall, and the alarm bell over it
        x, y = fdc; zp = levels[1][1] + .38; hx, hy = int(x > width / 2), int(y > depth / 2); xm = (w1 + um) * FT if hx else (w0 - um) * FT; ym = depth / 2 + (1 if hy else -1) * (4 * IN + BRANCH[two]['back'] * FT)
        g.sheet('sprinkler_piping', [(run([(xm, ym, zp), (xm, y - (.12 if hy else -.12), zp), (x, y - (.12 if hy else -.12), zp), (x, y - (.12 if hy else -.12), 1.0), (x, y, 1.0)], R15, 10), CPVC)], 'assumed', level='L1', tags=['Line to the fire department connection'])
        for h in (2.55, 2.4, 2.75):
            f = W.face((x + .45, y + (.1 if hy else -.1)), 1, h, .5)
            if f: g.hung('fire_alarm_devices', [(tube((0, 0, 0), (0, .03, 0), .04, 14), RED), (tube((0, .03, 0), (0, .075, 0), .102, 28), RED)], (*f[0], h), f[1], trust='assumed', tags=['Water flow alarm bell']); break
    for e in B.e[own:]: e['common'] = True
