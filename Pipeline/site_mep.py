"""Storm drain, sewer, water and site electric, in the site frame of ground.py (meters east, north, elevation over the datum).

Routes: the civil drawing (lines inside it) and sheets C300 to C420 of 07.24.26 for what it keeps in external files (storm pipe, the 8 in sewer
mains, the 6 in water main), read off the sheets to about a foot. Inverts, rims and sizes: C300, C310, C410, C411.
Electric: ES1.1 and ES1.2. Those sheets give no depths for water and electric: 3 ft and 2.5 ft of cover are assumed.
"""
import math
import numpy as np
from ground import *
from meshout import box_tris
from mep import tube, run, cylinder

CONC = (.72, .71, .68, 1); PVC = (.35, .62, .38, 1); BLUE = (.16, .42, .80, 1); IRON = (.22, .23, .25, 1); RED = (.78, .12, .10, 1); YEL = (.93, .80, .25, 1); OR = (.90, .48, .16, 1)
STORM = [  # (name, x ft, y ft, top, pipe from here to, end invert there, invert here, slope %, length)
    ('B03.03.01.02A', -542.5, 10.5, 20.04, (-503.5, 73.5), 14.78, 15.81, 1.40, 74), ('B03.03.01.01B', -359, 21, 19.34, (-369.5, 92), 12.60, 13.23, .88, 72), ('B03.03.01.02B', -169.5, 44, 19.09, (-359, 21), 13.23, 14.90, .88, 191)]
SEWER = [((-366, 14, 14.00), (-49, 56, 11.20), 19.51), ((309, 15, 13.30), (384, 13, 13.00), 19.30), ((520, 8, 13.50), (448, 10.5, 13.00), 19.66)]      # 8 in mains: manhole, existing manhole, rim
TIES = [(-366, 14, 14.10), (309, 15, 13.40), (520, 8, 14.00), (391, 13, 13.00), (438, 11, 13.00)]
WATER = [((382, -8.4), (226, -2.4)), ((447, -2), (603, -8))]                                                                                         # 6 in C900 to the moved hydrants
HYDRANTS = [(-285, 57, 'proposed'), (-158, 74, 'proposed'), (226, -2.4, 'PR4287, moved'), (603, -8, 'PR4288, moved')]
TRANSFORMERS = [(-397.2, -78.3), (-36.6, -44.1), (163.9, -82.4), (451.2, -84.2)]
w = lambda x, y: (-379.8 + (x - 1007) / 1.667, -73.5 - (y - 668) / 1.667); e = lambda x, y: (170.5 + (x - 712) / 1.667, -63.2 - (y - 675) / 1.667)
POWER = [[w(*q) for q in L] for L in (((978, 676), (893, 688), (836, 690), (806, 727), (790, 752), (748, 752), (748, 722)), ((978, 676), (1000, 626)), ((978, 676), (978, 688), (1139, 668), (1141, 605)),
        ((1579, 619), (1579, 626), (1281, 654), (1279, 592)), ((1579, 619), (1540, 615), (1420, 625), (1420, 575)), ((1482, 530), (1470, 390)), ((757, 628), (706, 510), (740, 455)))] + \
        [[e(*q) for q in L] for L in (((701, 707), (706, 632)), ((701, 707), (712, 707), (1072, 697), (1072, 640)), ((1180, 710), (1158, 690), (1158, 640)), ((1180, 710), (1525, 698), (1525, 655)), ((777, 592), (717, 510)), ((1458, 603), (1522, 525)))]

def build(smesh, one, inlot):
    z = lambda ft: (ft - DATUM) * F; P = lambda x, y, el: (x * F, y * F, z(el)); g = lambda x, y: float(height(x * F, y * F))
    # --- storm drain: 18 in concrete pipe, 3 x 3 grate inlets, 4 in perforated underdrains
    for name, x, y, top, to, i1, i0, sl, n in STORM:
        smesh('storm_drain', tube(P(x, y, i0 + .75), P(*to, i1 + .75), .285, 14), CONC, tags=[f'18 in RCP, {n} ft at {sl}%', 'C300, C310'])
        a = .5 * 3.5 * F; h = z(i0 - .75); t = z(top); B = [box_tris(-a, -a, h, a, a, h + .15)] + [box_tris(*q) for q in ((-a, -a, h, a, -a + .09, t - .05), (-a, a - .09, h, a, a, t - .05), (-a, -a, h, -a + .09, a, t - .05), (a - .09, -a, h, a, a, t - .05))]
        G = [box_tris(v, -a, t - .05, v + .03, a, t + .075) for v in np.linspace(-a, a - .03, 13)] + [box_tris(-a, v, t - .05, a, v + .03, t + .07) for v in (-a, 0, a - .03)]
        one('storm_drain', 'hf', [(np.concatenate(B), CONC), (np.concatenate(G), IRON)], (x * F, y * F), 0, z=0., tags=[f'Grate inlet {name}', f'top {top}, invert out {i0}'])
    for p in civil:
        if p[0] == 'PIPE-STRM-UNDR':
            a = pts(p); smesh('storm_drain', run([(*q, float(height(*q)) - .55) for q in a], .055, 8), (.15, .15, .16, 1), tags=['4 in perforated underdrain', 'depth assumed'])
    for p, r in ins('SDCB'):      # surveyed catch basins in the streets
        if abs(p[0]) < 222 and abs(p[1]) < 60: h = float(height(*p)); one('existing_utilities', 'hf', [(box_tris(-.45, -.45, h - .05, .45, .45, h + .03), CONC), (np.concatenate([box_tris(-.4, v, h + .03, .4, v + .05, h + .045) for v in np.arange(-.4, .36, .1)]), IRON)], p, r, z=0., existing=True, tags=['Existing catch basin (survey)'])
    # --- sewer
    R = 8 * .0127 + .006
    for (x0, y0, i0), (x1, y1, i1), rim in SEWER:
        smesh('sanitary_sewer', tube(P(x0, y0, i0 + .33), P(x1, y1, i1 + .33), R, 10), PVC, tags=['8 in SDR 26 PVC main', 'C410, C411'])
        one('sanitary_sewer', 'hf', [(np.concatenate([cylinder(0, 0, .70, z(i0 - .5), z(rim - 1.5), 18), cylinder(0, 0, .42, z(rim - 1.5), z(rim) + .05, 16)]), CONC), (cylinder(0, 0, .33, z(rim) + .05, z(rim) + .08, 16), IRON)], (x0 * F, y0 * F), 0, z=0., tags=[f'Sewer manhole, rim {rim}, invert out {i0}'])
    lines = [pts(p) / F for p in civil if p[0] == 'UTIL-SSWR' and p[1] in ('line', 'closed')]; lines = [l for l in lines if np.hypot(*(l[0] - l[-1])) > 1 and abs(l[0][0]) < 800]
    net = [tuple(t) for t in TIES]; todo = list(lines)
    while todo:      # follow the services uphill from the mains at 2 percent
        best = None
        for k, l in enumerate(todo):
            for x, y, i in net:
                d = np.hypot(l[:, 0] - x, l[:, 1] - y); j = int(np.argmin(d))
                if best is None or d[j] < best[0]: best = (d[j], k, j, i)
        for (x0, y0, i0), (x1, y1, i1), _ in SEWER:      # or from a point along a main
            q, v = np.array((x0, y0)), np.array((x1 - x0, y1 - y0))
            for k, l in enumerate(todo):
                for j in (0, len(l) - 1):
                    t = float(np.clip((l[j] - q) @ v / (v @ v), 0, 1)); d = np.hypot(*(l[j] - q - v * t))
                    if d < best[0]: best = (d, k, j, i0 + (i1 - i0) * t + .25)
        d, k, j, i = best; l = todo.pop(k)
        if d > 12: print('sewer line off the network', l.round(0).tolist()); continue
        el = np.zeros(len(l)); el[j] = i
        for a in range(j + 1, len(l)): el[a] = el[a - 1] + .02 * np.hypot(*(l[a] - l[a - 1]))
        for a in range(j - 1, -1, -1): el[a] = el[a + 1] + .02 * np.hypot(*(l[a] - l[a + 1]))
        net += [(q[0], q[1], v) for q, v in zip(l, el)]
        smesh('sewer_services', run([P(q[0], q[1], v + .25) for q, v in zip(l, el)], .084, 8), PVC, tags=['6 in SDR 26 PVC service at 2%'])
    for p, r in [(pts(q)[0], 0) for q in civil if q[1] == 'insert' and q[3][0] == 'UTIL-SWR_CLEANOUT']:
        if abs(p[0]) > 235: continue
        k = min(net, key=lambda q: math.hypot(q[0] - p[0] / F, q[1] - p[1] / F)); gz = float(height(*p)); one('sewer_services', 'hf', [(cylinder(0, 0, .057, z(k[2]), gz + .09, 8), PVC), (cylinder(0, 0, .085, gz + .09, gz + .11, 10), IRON)], p, 0, z=0., tags=['Cleanout'])
    # --- water
    down = lambda q, d: (q[0], q[1], float(height(*q)) - d)
    for a, b in WATER:
        a, b = np.array(a) * F, np.array(b) * F; smesh('water_main', run([down(a + (b - a) * t, .99) for t in np.linspace(0, 1, 9)], .088, 10), BLUE, tags=['6 in C900 PVC, 148 ft', 'depth assumed'])
    for p in civil:
        if p[0] != 'UTIL-WATR' or p[1] not in ('line', 'closed'): continue
        a = pts(p); n = np.hypot(*(a[0] - a[-1])) / F
        if n < 4 or any(inside(q, *a.mean(0)) for q in footp.values()): continue
        smesh('water_services', run([down(q, .99) for q in dense(a, 4.)], .045, 8), BLUE, tags=['3 in HDPE water and fire service', 'depth assumed'])
    for p, r in ins('UTIL-WTR_WATER METER'): h = float(height(*p)); one('water_services', 'hf', [(box_tris(-.33, -.5, h - .55, .33, .5, h + .075), (.30, .34, .30, 1)), (cylinder(0, 0, .17, h + .075, h + .085, 12), IRON)], p, r, z=0., tags=['Water meter box'])
    for p, r in ins('DW_Valve'): h = float(height(*p)); one('water_services', 'hf', [(cylinder(0, 0, .085, h - .8, h + .08, 10), BLUE), (cylinder(0, 0, .10, h + .08, h + .10, 10), IRON)], p, 0, z=0., tags=['Gate valve box'])
    for x, y, what in HYDRANTS:
        h = g(x, y) + .05; one('hydrants', 'hf', [(np.concatenate([cylinder(0, 0, .16, h, h + .04, 12), cylinder(0, 0, .10, h + .04, h + .62, 12), cylinder(0, 0, .125, h + .62, h + .68, 12), cylinder(0, 0, .075, h + .68, h + .78, 10), box_tris(-.20, -.05, h + .42, .20, .05, h + .52), box_tris(-.065, -.21, h + .36, .065, 0, h + .50)]), RED), (cylinder(0, 0, .085, h - .95, h, 8), IRON)], (x * F, y * F), 0, z=0., tags=[f'Fire hydrant ({what})'])
    for p, r in ins('fdc'):      # fire department connection on the building wall
        d, lx, ly, b = nearest(p); o = (FFE[b] - DATUM) * F; one('hydrants', 'hf', [(box_tris(-.11, -.04, o + .85, .11, .04, o + 1.07), RED), (np.concatenate([box_tris(-.10, -.12, o + .90, -.02, -.04, o + 1.0), box_tris(.02, -.12, o + .90, .10, -.04, o + 1.0)]), (.72, .60, .28, 1))], p, math.degrees(PLACE[b][1]) + (180 if ly > DEPTH / 2 else 0), z=0., tags=['Fire department connection, location by others'])
    # --- electric
    for L in POWER:
        L = [np.array(q) * F for q in L]; A = dense(np.array(L), 3.)
        smesh('site_electric', np.concatenate([run([down(q, .80) for q in A], .06, 8)]), YEL, tags=['Electric service conduit (UGE)', 'depth assumed']); 
        if len(L) > 2 or np.hypot(*(L[0] - L[-1])) < 25: smesh('site_electric', run([down(q + [.45, .45], .80) for q in A], .03, 6), OR, tags=['2 in fiber conduit (UGC)', 'depth assumed'])
    for x, y in TRANSFORMERS:
        h = g(x, y) + .05; one('transformers', 'hf', [(box_tris(-.9, -.9, h - .05, .9, .9, h + .12), CONC), (box_tris(-.7, -.65, h + .12, .7, .65, h + 1.25), (.25, .36, .27, 1)), (box_tris(-.66, -.67, h + .2, .66, -.65, h + 1.18), (.22, .32, .24, 1))], (x * F, y * F), 0, z=0., tags=['Pad transformer', 'location approximate on ES1.1 and ES1.2'])
