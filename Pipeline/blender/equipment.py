"""Condensers and mailboxes in fine detail.

Condenser: Goodman GLZS4MA2410 / GLZS4MA3010 heat pump (heat pump schedule, M1.1): square cabinet in Goodman's
architectural grey, louvered steel coil guards on four sides around the coil, corner posts, top with the fan
discharge grille, fan and motor, service corner with the control box cover and refrigerant service valves, base pan
on feet. Size: the record's (the plan block), 29 x 31.5 x 29 in. The 2-ton unit's catalog height is near this; the
2-1/2 ton unit is a little larger.
Mailboxes: Salsbury 3300 series cluster box units in sandstone (signed Phase 2 mailbox layout, 08.13.2026):
3316 = 16 tenant doors in two columns of 8 and 2 parcel lockers; 3306 = 8 tenant doors and 4 parcel lockers.
Structure C (Bldgs 7-11): four 3316; Structures A (Bldgs 12-13 and 14-15): one 3306 and one 3316 each. Each unit
stands on its pedestal, 62-1/2 in. overall; numbered doors with cam locks, outgoing mail slot, master doors.
blender -b -P equipment.py [-- condenser | mailboxes]
"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *
from lib import _parts

E_ = 'Equipment'


def condenser():
    reset(); W, H, D = 29.13, 31.5, 29.13; a = W / 2; b = D / 2
    feet = 1.2; base = 2.6; top0 = H - 3.4
    for x in (-a + 2, a - 2):
        for z in (-b + 2, b - 2): bevel_box(x - 1.5, 0, z - 1.5, x + 1.5, feet, z + 1.5, 'insul', .1, 'foot')
    bevel_box(-a, feet, -b, a, feet + base, b, 'goodman', .2, 'base pan')
    post = 2.2
    for x in (-a, a - post):
        for z in (-b, b - post): bevel_box(x, feet + base, z, x + post, top0, z + post, 'goodman', .15, 'corner post')
    # coil behind louvered guards on the four sides; the service corner panel covers part of the +z / +x corner
    ci = 1.6
    for side in range(4):
        L = W - 2 * post; y0, y1 = feet + base + .3, top0 - .4
        def put(x0, x1, z0, z1, m, nm):
            if side == 0: box(x0, y0, z0 + b - 1.2, x1, y1, z1 + b - 1.2, m, 0, name=nm)
        n = int((y1 - y0) / .75)
        for k in range(n):
            yy = y0 + k * (y1 - y0) / n
            s0 = (-a + post, a - post)
            if side == 0: prism_yz([(yy, b - .15), (yy + .5, b - .05), (yy + .55, b - .7), (yy + .05, b - .8)], s0[0], s0[1], 'guard', 'louver')
            elif side == 1: prism_yz([(yy, -b + .15), (yy + .5, -b + .05), (yy + .55, -b + .7), (yy + .05, -b + .8)], s0[0], s0[1], 'guard', 'louver')
            elif side == 2: prism_zx([(-b + post, a - .15), (-b + post, a - .8), (b - post - (8 if True else 0), a - .8), (b - post - 8, a - .15)], yy, yy + .5, 'guard', 'louver')
            else: prism_zx([(-b + post, -a + .15), (-b + post, -a + .8), (b - post, -a + .8), (b - post, -a + .15)], yy, yy + .5, 'guard', 'louver')
    # the coil itself, seen through the louvers: fins and copper hairpins
    box(-a + ci, feet + base, -b + ci, a - ci, top0, -b + ci + 1.0, 'fin', 0, name='coil')
    box(-a + ci, feet + base, b - ci - 1.0, a - ci, top0, b - ci, 'fin', 0, name='coil')
    box(-a + ci, feet + base, -b + ci + 1, -a + ci + 1.0, top0, b - ci - 1, 'fin', 0, name='coil')
    box(a - ci - 1.0, feet + base, -b + ci + 1, a - ci, top0, b - ci - 9, 'fin', 0, name='coil')
    for y in np.linspace(feet + base + 2, top0 - 2, 8):
        tube(curve([(a - ci - .5, y, b - ci - 9.5), (a - ci + .3, y + .6, b - ci - 9.2), (a - ci - .5, y + 1.2, b - ci - 9.5)], 3), .19, 'copper_d', 8, 'hairpin')
    # service corner (the +x side next to +z): access panel over the control box, valves under it
    bevel_box(a - .5, feet + base + .5, b - post - 8, a + .25, top0 - 1.5, b - post, 'goodman', .1, 'service panel')
    for k in range(4): box(a + .2, top0 - 4 - k * .6, b - post - 6.5, a + .3, top0 - 3.7 - k * .6, b - post - 1.5, 'guard', 0, name='vent')
    bevel_box(a + .2, top0 - 10, b - post - 5.5, a + .35, top0 - 7.5, b - post - 2.5, 'label', .05, 'rating plate')
    for z, r in ((b - post - 5.5, .55), (b - post - 2.8, .4)):
        cyl((a + .3, feet + base + 3, z), (a + 2.4, feet + base + 3, z), r, 'brass', 12, name='service valve')
        lathe([(r + .25, 0), (r + .25, .9), (r * .6, 1.0)], (a + 1.2, feet + base + 3 + r, z), 'brass', 6, 'y', 'valve cap')
    # top: cap with the discharge opening, wire grille, fan blades, motor
    bevel_box(-a, top0, -b, a, top0 + 1.4, b, 'goodman', .25, 'top')
    R = 11.0; yt = top0 + 1.4
    lathe([(R + .5, 0), (R + .5, .45), (R, .6)], (0, yt, 0), 'goodman', 48, 'y', 'orifice ring')
    lathe([(R - .1, -3.5), (R - .1, .4)], (0, yt, 0), 'insul', 48, 'y', 'orifice', cap0=False, cap1=False)
    for k in range(4):
        t = k * math.pi / 2 + .3; d = np.array([math.cos(t), 0, math.sin(t)]); e = np.array([-math.sin(t), 0, math.cos(t)])
        c = np.array([0, yt - 2.2, 0]); q = [c + d * 2.5 - e * 1.5, c + d * 10 - e * 3.2 + [0, .6, 0], c + d * 10 + e * 3.2 - [0, .6, 0], c + d * 2.5 + e * 1.5]
        obj('fan blade', [tuple(p) for p in q], [(0, 1, 2, 3)], 'darkgrey', smooth=0)
    cyl((0, yt - 6, 0), (0, yt - 1.6, 0), 2.6, 'insul', 20, name='fan motor')
    for r in np.arange(2.5, R + .4, .9): lathe([(r - .07, .45), (r + .07, .45), (r + .07, .6), (r - .07, .6)], (0, yt, 0), 'guard', 40, 'y', 'grille ring')
    for k in range(16):
        t = k * math.pi / 8; d = np.array([math.cos(t), 0, math.sin(t)]); tube([(0, yt + .62, 0) + d * 1.5, (0, yt + .62, 0) + d * (R + .4)], .08, 'guard', 5, 'grille spoke')
    lathe([(2.6, .4), (2.6, .9), (0, 1.0)], (0, yt, 0), 'guard', 24, 'y', 'grille hub')
    bevel_box(-3.2, top0 - 3.6, b + .05, 3.2, top0 - 2.2, b + .15, 'grey', .1, 'badge')     # maker's badge (no lettering)
    return save('condenser', W, H, D, E_, 'Goodman GLZS4MA2410/3010 heat pump, M1.1; size of the record')


def cbu(x0, doors, parcels, layout):
    """One cluster box unit standing on y = 0 with its front at +z; x0 its left edge. Returns its right edge."""
    W, Dp, ped = 30.5, 17.5, 22.0      # body width, depth; pedestal height (overall 62-1/2 in.)
    Hb = 62.5 - ped; x1 = x0 + W; z0, z1 = -Dp / 2, Dp / 2; m = 'sand'
    # pedestal: column on a base plate, skirt
    bevel_box(x0 + 9, 0, -6, x1 - 9, .5, 6, m, .1, 'base plate')
    bevel_box(x0 + 11.5, .5, -3.5, x1 - 11.5, ped - 1.5, 3.5, m, .15, 'pedestal')
    bevel_box(x0 + 2, ped - 1.6, z0 + 2, x1 - 2, ped, z1 - 2, m, .15, 'skirt')
    for xx in (x0 + 10.5, x1 - 13):
        for zz in (-4.8, 4.8): cyl((xx + 1.2, .5, zz), (xx + 1.2, 1.4, zz), .45, 'steel_d', 6, name='anchor nut')
    # body with sloped hood
    bevel_box(x0, ped, z0, x1, ped + Hb, z1 - .6, m, .2, 'body')
    prism_yz([(ped + Hb, z0 - .3), (ped + Hb, z1 + .6), (ped + Hb + 2.2, z1 - .4), (ped + Hb + 2.6, z0)], x0 - .3, x1 + .3, m, 'hood', bevel=.15)
    # front: two master door panels (columns), each with its compartment doors
    fz = z1 - .6; col = (W - 1.5) / 2; gap = .12
    for c in range(2):
        cx0 = x0 + .75 + c * (col + .0); cx1 = cx0 + col
        bevel_box(cx0, ped + .75, fz, cx1, ped + Hb - .75, fz + .3, m, .08, 'master door')
        items = layout[c]
        y = ped + Hb - 2.0
        for kind, label in items:
            h = {'A': 3.125, 'P': 10.25, 'PL': 13.75, 'O': 3.125, 'M': 6.0}[kind]
            ya = y - h
            bevel_box(cx0 + .5, ya + gap, fz + .3, cx1 - .5, y - gap, fz + .5, m, .06, 'compartment door')
            if kind in ('A', 'P', 'PL', 'O'):
                lathe([(.38, 0), (.38, .12), (.25, .16)], (cx1 - 2.0, (ya + y) / 2, fz + .5), 'keyhole', 14, 'z', 'cam lock')
                box(cx0 + 1.2, (ya + y) / 2 - .35, fz + .5, cx0 + 2.9, (ya + y) / 2 + .35, fz + .54, 'numplate', 0, name='number plate')
            if kind == 'O':
                box(cx0 + 2.0, ya + 1.1, fz + .45, cx1 - 3.2, ya + 1.9, fz + .56, 'gloss', 0, name='outgoing mail slot')
            if kind == 'M':
                lathe([(.55, 0), (.55, .15), (.3, .2)], ((cx0 + cx1) / 2, (ya + y) / 2, fz + .5), 'keyhole', 16, 'z', 'master lock')
            y = ya
    for xx in (x0 + .9, x1 - .9):      # piano hinges of the master doors
        box(xx - .15, ped + 1, fz + .3, xx + .15, ped + Hb - 1, fz + .55, 'steel_d', 0, name='hinge')
    return x1


L3316 = [[('A', 1)] * 8 + [('P', '1P')], [('A', 9)] * 8 + [('P', '2P')]]
L3306 = [[('A', 1)] * 8 + [('P', '1P')], [('O', 0), ('PL', '2P'), ('PL', '3P'), ('M', 0)]]


def bank(name, units, size):
    """A row of cluster box units filling a record: size in meters (depth, height, length along the row)."""
    reset(); gap = 2.0; W = 30.5
    tot = len(units) * W + (len(units) - 1) * gap; x = -tot / 2
    for u in units: x = cbu(x, 0, 0, L3316 if u == '3316' else L3306) + gap
    for o in _parts: o.location.z -= size[1] / 2      # the record's center is mid-height
    # the record runs the row along its z axis and faces +x: turn the bank (front +z) to face -x, where the old shape had its doors
    return save_fit(name, size, 'x', -1, E_, 'Salsbury 3300 series CBU ' + ' + '.join(units) + ', sandstone; signed mailbox layout 08.13.2026', blend_name='mailboxes_' + '_'.join(units))


def mailboxes():
    t = 0; seen = set()
    for e in elements():
        if e['category'] != 'mailboxes' or e['fixture'] in seen: continue
        seen.add(e['fixture']); n = round(e['size'][2] / .86)
        units = ['3316'] * 4 if n >= 4 else ['3306', '3316']
        t += bank(e['fixture'], units, e['size'])
    return t


if __name__ == '__main__':
    want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else ['condenser', 'mailboxes']
    if 'condenser' in want: condenser()
    if 'mailboxes' in want: mailboxes()
