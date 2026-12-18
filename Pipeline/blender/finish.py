"""Bath, closet and window finish-out, and the last plain items (Pipeline/finishout.py places them).

Interior finish schedule (G1.1 / finish schedules of each building) and interior elevations A6.0-A6.2:
- Bathroom 1 shower, upper floors and Type B units: 70 in. tall x 60 in. clear glass sliding door, chrome (Basco
  CLCH05A6070CLSV or equal). Type A units: 36 in. straight shower rod, chrome (ULINE H-12007 or equal), with curtain.
  Bathroom 2 tub/shower, 2-bedroom units: 5 ft curved shower rod, chrome (Better Home Products), with curtain.
- Better Home Products Noe Valley accessories, satin nickel: euro paper holder, 24 in. towel bar, hand towel ring.
- Blinds: 2 in. faux wood, white.
- Closets and laundry: vinyl coated wire shelving with rod, shelf at 5'-9" (A6.0-A6.2 W.I.C. and laundry).
- Attic access: Cendrex fire rated insulated access door 22 x 30 in the breezeway ceiling (A5.5 d13), white.
Last plain items: sprinkler riser room door (ThermaTru steel 2-panel, 1 hr, A5.5 d0, with its sign), maintenance
building doors (steel, flush) and garage doors (sectional, pre-finished white), golf parking lights type M
(RP Lighting 8556 motion sensor disk light, E5.1).
Pantries: five vinyl coated wire shelves, 12 in. deep, tops at 18, 34, 50, 66, 82 in. (A6.0/A6.1 detail 14).
Attic draftstops: 1/2 in. gypsum board under the breezeway roof (A4.0, A5.2 detail 6), with the Cendrex PFI 24 x 48
1 hr access door (white, piano hinge, key operated slam latch).
Project sign (C820): double-face 0.75 x 27 x 72 in. PVC face, SW 6458 Restful with SW 9163 Tin Lizzie lettering,
5 x 5 in. white vinyl posts with ball caps, 1 x 6.25 x 45 in. Now Leasing rider on chains; type S Barn Light bullet
lights (E5.1), black (the developer selects the finish), on ground stakes.
blender -b -P finish.py      (blender -b -P finish.py -- new  makes only the pantry, draftstop and sign models)
"""
import sys, os, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *
from lib import _parts
import windows

G = 'Finish-out'
M.update(chrome2=((.86, .87, .88), .10, .9, 0), curtain=((.93, .93, .91), .85, 0, 0), wire=((.95, .95, .94), .45, 0, 0),
         blind=((.95, .945, .93), .55, 0, 0), cord=((.90, .90, .88), .7, 0, 0), fwhite=((.93, .93, .91), .45, 0, 0),
         ssteel=((.72, .72, .70), .45, .2, 0), riser=((.95, .94, .90), .45, 0, 0), sign_red=((.70, .10, .08), .5, 0, 0))
M.update(pallet=((.70, .55, .36), .85, 0, 0), lumber_y=((.86, .72, .50), .8, 0, 0), strap=((.15, .15, .16), .5, .5, 0), gypsheet=((.93, .93, .91), .9, 0, 0),
         gapline=((.70, .70, .69), .9, 0, 0), rebar=((.36, .24, .18), .7, .5, 0), shingle_b=((.30, .31, .33), .9, 0, 0), crate=((.80, .67, .48), .85, 0, 0),
         cardboard=((.66, .52, .35), .9, 0, 0), wrap=((.92, .93, .95), .2, 0, 0), mk_yellow=((.96, .78, .10), .5, 0, 0), mk_blue=((.20, .52, .86), .5, 0, 0),
         mk_orange=((.95, .45, .10), .5, 0, 0), mk_black=((.05, .05, .05), .6, 0, 0), mk_white=((.97, .97, .97), .6, 0, 0), mk_base=((.20, .20, .21), .7, 0, 0))
M.update(zoysia1=((.30, .44, .17), .6, 0, .55), zoysia2=((.36, .50, .20), .6, 0, .55), zoysia3=((.26, .39, .14), .6, 0, .55),
         gyp=((.90, .89, .85), .85, 0, 0), restful=((.62, .68, .58), .55, 0, 0), tinlizzie=((.27, .27, .26), .6, 0, 0))
OPAC['shglass'] = .18
M['shglass'] = ((.80, .86, .86), .03, 0, 0)


def shower_door(W):
    """Bypass sliding glass door across a shower opening W in. wide; floor at y = 0, front at +z (inches)."""
    H = 72.0; x0, x1 = -W / 2, W / 2
    bevel_box(x0, 0, -1.2, x1, .9, 1.2, 'chrome2', .1, 'bottom track')
    bevel_box(x0, H - 1.6, -1.3, x1, H, 1.3, 'chrome2', .15, 'header')
    for x in (x0, x1 - .9): bevel_box(x, .9, -1.0, x + .9, H - 1.6, 1.0, 'chrome2', .1, 'wall jamb')
    pw = (W - 1.8) / 2 + 1.5
    for k, (a, z) in enumerate(((x0 + .9, -.45), (x1 - .9 - pw, .45))):
        box(a, 1.2, z - .12, a + pw, H - 2.2, z + .12, 'shglass', 0, name='glass panel')
        for xx in (a, a + pw - .35): box(xx, 1.2, z - .2, xx + .35, H - 2.2, z + .2, 'chrome2', 0, name='panel edge')
        for xx in (a + 2, a + pw - 3): cyl((xx, H - 2.6, z), (xx, H - 2.6, z + .5 * (1 if z > 0 else -1)), .55, 'chrome2', 12, name='roller')
    # towel bar handle on the outer panel, and a knob inside
    a = x1 - .9 - pw; zf = .45 + .12
    for y in (36.0, 54.0): cyl((a + pw - 6, y, zf), (a + pw - 6, y, zf + 1.8), .3, 'chrome2', 10, name='bar post')
    cyl((a + pw - 6, 35.5, zf + 1.8), (a + pw - 6, 54.5, zf + 1.8), .4, 'chrome2', 12, name='towel bar handle')
    lathe([(.7, 0), (.7, -.4), (.4, -.9), (0, -1.0)], (x0 + .9 + pw - 4, 45, -.45 - .12), 'chrome2', 14, 'z', 'knob')


def shower_rod(W, curved, curtain=True, y=76.0):
    x0, x1 = -W / 2, W / 2; bow = 5.0 if curved else 0
    pts = [(x0, y, 0)] + ([(x0 + 4, y, bow * .55), (0, y, bow), (x1 - 4, y, bow * .55)] if curved else []) + [(x1, y, 0)]
    tube(curve(pts, 6) if curved else np.array(pts), .5, 'chrome2', 12, 'shower rod')
    for x in (x0, x1): cyl((x, y, 0), (x + (.5 if x < 0 else -.5), y, 0), 1.4, 'chrome2', 16, name='flange')
    if curtain:
        n = int(W / 5.5); c = curve(pts, 6) if curved else np.array([(x0 + (x1 - x0) * t, y, 0) for t in np.linspace(0, 1, 30)])
        rings = []
        for yy in (y - 1.6, 8.0):
            ring = []
            for t in np.linspace(0, 1, 60):
                i = t * (len(c) - 1); p = c[int(i)] + (c[min(int(i) + 1, len(c) - 1)] - c[int(i)]) * (i - int(i))
                ring.append((p[0], yy, p[2] + 1.3 * math.sin(t * n * 2 * math.pi) + .4))
            rings.append(ring)
        loft(rings, 'curtain', 'curtain', close=False, cap0=False, cap1=False, smooth=60)
        for k in range(n + 1):
            i = k / n * (len(c) - 1); p = c[int(i)] + (c[min(int(i) + 1, len(c) - 1)] - c[int(i)]) * (i - int(i))
            t = np.linspace(0, 2 * math.pi, 13); tube(np.stack([np.full(13, p[0]), y - .4 + .9 * np.cos(t) - .9, p[2] + .9 * np.sin(t)], 1), .08, 'chrome2', 5, 'ring')


def paper_holder():
    """Euro paper holder: round post plate on the wall (z = 0), arm out to the side."""
    lathe([(1.25, 0), (1.25, .25), (1.0, .4), (.45, .5), (.42, 2.0)], (0, 0, 0), 'satin', 24, 'z', 'post')
    tube([(0, 0, 1.9), (2.5, 0, 1.9), (5.6, 0, 1.9), (5.9, .4, 1.9)], .28, 'satin', 10, 'arm')


def towel_bar(L=24.0):
    for x in (-L / 2 - .9, L / 2 + .9):
        lathe([(1.0, 0), (1.0, .25), (.8, .4), (.4, .5), (.38, 2.6)], (x, 0, 0), 'satin', 20, 'z', 'post')
    cyl((-L / 2 - 1.3, 0, 2.4), (L / 2 + 1.3, 0, 2.4), .38, 'satin', 14, name='bar')


def towel_ring():
    lathe([(1.0, 0), (1.0, .25), (.8, .4), (.4, .5), (.38, 2.0)], (0, 0, 0), 'satin', 20, 'z', 'post')
    t = np.linspace(0, 2 * math.pi, 41); tube(np.stack([3.0 * np.sin(t), -3.4 + 3.0 * np.cos(t), np.full(41, 2.1)], 1), .22, 'satin', 8, 'ring')
    cyl((0, -.6, 2.1), (0, .2, 2.1), .3, 'satin', 10, name='hanger')


def robe_hook():
    """Noe Valley single robe hook, satin nickel: round post on the wall (z = 0), hook curling up at the end."""
    lathe([(.8, 0), (.8, .2), (.6, .35), (.3, .45), (.28, 1.2)], (0, 0, 0), 'satin', 20, 'z', 'post')
    tube([(0, 0, 1.1), (0, -.3, 1.8), (0, -.2, 2.25), (0, .5, 2.4), (0, 1.0, 2.3)], .22, 'satin', 10, 'hook')
    lathe([(.3, 0), (.3, .1), (0, .25)], (0, 1.0, 2.3), 'satin', 12, 'z', 'tip')


def grab_bar(L):
    """1 1/4 in. stainless grab bar, 1 1/2 in. off the wall (z = 0 is 1 1/2 in. out from the wall), centered at y = 1.6."""
    y = 1.6; zb = 0.0
    tube([(-L / 2, y, zb), (L / 2, y, zb)], .625, 'ssteel', 16, 'bar')
    for sg in (1, -1):
        x = sg * (L / 2)
        tube([(x, y, zb), (x + sg * .9, y, zb - .3), (x + sg * 1.1, y, -1.2)], .625, 'ssteel', 16, 'return')
        cyl((x + sg * 1.1, y, -1.5), (x + sg * 1.1, y, -1.15), 1.5, 'ssteel', 24, name='flange')


def wire_mesh(W, D, s=6.0):
    """6x6 W1.4 welded wire mesh sheet W x D in., on chairs; y from 0 to .8 in."""
    t = .16
    for x in np.arange(-W / 2 + 1, W / 2, s): box(x - t / 2, .45, -D / 2, x + t / 2, .45 + t, D / 2, 'steel_d', 0, name='wire')
    for z in np.arange(-D / 2 + 1, D / 2, s): box(-W / 2, .45 + t, z - t / 2, W / 2, .45 + 2 * t, z + t / 2, 'steel_d', 0, name='wire')
    for x in np.arange(-W / 2 + 12, W / 2, 36.0):
        for z in np.arange(-D / 2 + 12, D / 2, 36.0): box(x - .4, 0, z - .4, x + .4, .45, z + .4, 'pvc', 0, name='chair')


def grass_tuft():
    """Empire zoysia tuft for the blades on the sod: 30 blades, 2 1/2 to 3 in. long, in a 9 in. patch."""
    rng = np.random.default_rng(3)
    blades = {k: ([], []) for k in ('zoysia1', 'zoysia2', 'zoysia3')}
    for b in range(30):
        r, a = 4.2 * np.sqrt(rng.random()), rng.random() * 2 * np.pi; x0, z0 = r * np.cos(a), r * np.sin(a)
        L = rng.uniform(2.0, 3.0); lean = rng.uniform(.2, .6); d = rng.random() * 2 * np.pi; w = .12
        side = np.array([-np.sin(d), 0, np.cos(d)]) * w / 2
        V, F = blades[('zoysia1', 'zoysia2', 'zoysia3')[b % 3]]
        pts = []
        for k, t in enumerate(np.linspace(0, 1, 3)):
            c = np.array([x0 + np.cos(d) * lean * L * t * t, L * t * (1 - .25 * lean * t), z0 + np.sin(d) * lean * L * t * t])
            s = side * (1 - .85 * t)
            pts.append((c - s, c + s))
        n0 = len(V)
        for p, q in pts: V.extend([tuple(p), tuple(q)])
        for k in range(2): F.append((n0 + 2 * k, n0 + 2 * k + 1, n0 + 2 * k + 3, n0 + 2 * k + 2))
    for m, (V, F) in blades.items():
        if V: obj('grass blades', V, F, m, 0, smooth=0)


def pallet(W, D):
    """Wood pallet W x D in., 5 1/2 in. high: three stringers and top deck boards; y = 0 on the ground."""
    for z in (-D / 2 + 1.75, 0, D / 2 - 1.75): box(-W / 2, 0, z - 1.75, W / 2, 3.5, z + 1.75, 'pallet', 0, name='stringer')
    for x in np.linspace(-W / 2 + 2.75, W / 2 - 2.75, max(3, int(W / 7))): box(x - 2.75, 3.5, -D / 2, x + 2.75, 4.25, D / 2, 'pallet', 0, name='deck board')


def dunnage(L, D, n=3):
    for x in np.linspace(-L / 2 + 6, L / 2 - 6, n): box(x - 1.75, 0, -D / 2, x + 1.75, 3.5, D / 2, 'pallet', 0, name='dunnage')


def load(kind, W, H, D):
    """A delivery as it sits on site, W x H x D in., on the ground at y = 0."""
    if kind == 'lumber':
        dunnage(W, D, 4); y = 3.5; layers = int((H - 3.5) / 1.6)
        for k in range(layers):
            for z in np.arange(-D / 2 + 1.75, D / 2, 3.6): box(-W / 2 + (k % 2) * 3, y, z - 1.75, W / 2 - (1 - k % 2) * 3, y + 1.5, z + 1.75, 'lumber_y', 0, name='board')
            y += 1.55
        for x in (-W / 3, W / 3): box(x - .4, 3.4, -D / 2 - .1, x + .4, y + .1, D / 2 + .1, 'strap', 0, name='strap')
    elif kind == 'drywall':
        dunnage(W, D, 4); y = 3.5
        while y < H - .6:
            box(-W / 2, y, -D / 2, W / 2, y + .62, D / 2, 'gypsheet', .02, name='sheet'); box(-W / 2 + .2, y + .55, -D / 2 - .01, W / 2 - .2, y + .6, D / 2 + .01, 'gapline', 0, name='edge'); y += .63
    elif kind in ('rebar', 'steel'):
        dunnage(W, D, 3); m = 'rebar' if kind == 'rebar' else 'steel_d'; r = .3 if kind == 'rebar' else .45
        for y in np.arange(3.5 + r, H, 2 * r + .1):
            for z in np.arange(-D / 2 + r, D / 2 - r, 2 * r + .2): cyl((-W / 2, y, z), (W / 2, y, z), r, m, 6, name='bar')
    else:
        pallet(W, D); top = H; y0 = 4.3
        if kind == 'shingles':
            y = y0
            while y < top - 1:
                for z in (-D / 4, D / 4): bevel_box(-W / 2 + 1, y, z - D / 4 + .5, W / 2 - 1, y + 1.4, z + D / 4 - .5, 'shingle_b', .1, 'bundle')
                y += 1.5
        elif kind == 'crates':
            bevel_box(-W / 2 + .5, y0, -D / 2 + .5, W / 2 - .5, top, D / 2 - .5, 'crate', .2, 'crate')
            for x in np.linspace(-W / 2 + 2, W / 2 - 2, 4): box(x - 1.75, y0, -D / 2 + .3, x + 1.75, top, D / 2 - .3, 'pallet', 0, name='crate batten')
        else:
            n = 2 if W < 60 else 3
            for i in range(n):
                for k in range(2):
                    x0 = -W / 2 + .5 + i * (W - 1) / n; z0 = -D / 2 + .5 + k * (D - 1) / 2
                    bevel_box(x0 + .3, y0, z0 + .3, x0 + (W - 1) / n - .3, top - .6, z0 + (D - 1) / 2 - .3, 'cardboard', .3, 'box')


def marker(kind):
    """A task marker: a stake with a colored sign board and its symbol, 18 x 51 in.; y = 0 on the floor."""
    m = {'inspection': 'mk_yellow', 'clean': 'mk_blue', 'punch': 'mk_orange'}[kind]
    box(-.9, 0, -2.3, .9, 50, -.45, 'pallet', 0, name='stake'); bevel_box(-6, 0, -7.4, 6, 1.2, 4.6, 'mk_base', .2, 'base')
    bevel_box(-9, 36, -.4, 9, 51, .6, m, .3, 'sign board')
    for z in (.62,):
        s = 1; zz = (z, z + s * .05)
        a, b = sorted(zz)
        if kind == 'inspection':
            prism_xy([(-4, 43), (-2.2, 41.2), (4.5, 48), (3.3, 49.2), (-2.2, 43.8), (-2.8, 44.4)][::1], a, b, 'mk_black', 'check mark')
        elif kind == 'clean':
            box(-.5, 38.5, a, .5, 48.5, b, 'mk_white', 0, name='broom handle'); prism_xy([(-4, 37.5), (4, 37.5), (2.2, 41), (-2.2, 41)], a, b, 'mk_white', 'broom head')
        else:
            for k in range(3):
                y = 39.5 + k * 3.6; box(-6, y, a, -4.4, y + 1.6, b, 'mk_black', 0, name='box'); box(-3, y + .4, a, 6, y + 1.2, b, 'mk_black', 0, name='line')


def wire_shelf(L, rod=True, D=12.0):
    """Coated wire shelf with front lip; back on the wall (z = 0), shelf top at y = 0."""
    for k in range(int(D / 1.0) + 1):
        z = min(k * 1.0, D); tube([(-L / 2, 0, z), (L / 2, 0, z)], .09, 'wire', 4, 'shelf wire')
    for x in np.arange(-L / 2, L / 2 + .1, 1.0):
        tube([(x, 0, .3), (x, -.05, D), (x, -1.2, D + .3)], .07, 'wire', 4, 'shelf rib')
    tube([(-L / 2, -1.2, D + .3), (L / 2, -1.2, D + .3)], .12, 'wire', 5, 'front lip')
    for x in np.arange(-L / 2 + 4, L / 2, 30.0):
        tube([(x, 0, D), (x, -9, 0)], .13, 'wire', 6, 'support brace')
        bevel_box(x - .4, -9.6, 0, x + .4, -8.4, .5, 'wire', .1, 'brace clip')
    if rod:
        tube([(-L / 2, -1.0, D - 1.0), (L / 2, -1.0, D - 1.0)], .55, 'wire', 12, 'hanging rod')


def blinds(fixture, size):
    """2 in. faux wood blinds inside the window's interior trim, half lowered (tilted open)."""
    s = windows.survey(fixture, size); x0, x1 = s['fx']; y0, y1 = s['fy']; zi = s['fz'][0]
    zb = zi - 1.6; W = x1 - x0 - .5; ys = y0 + 1.75; top = y1 - .1
    bevel_box(-W / 2 + x0 + (x1 - x0) / 2, top - 2.0, zb - 1.2, W / 2 + x0 + (x1 - x0) / 2, top, zb + 1.2, 'blind', .1, 'head rail')
    cx = (x0 + x1) / 2; bottom = ys + (top - ys) * .45; n = int((top - 2.2 - bottom) / 1.75)
    for k in range(n):
        y = top - 2.4 - k * 1.75
        prism_yz([(y - .05, zb - 1.0), (y + .25, zb - 1.0), (y + .05, zb + 1.0), (y - .25, zb + 1.0)], cx - W / 2 + .1, cx + W / 2 - .1, 'blind', 'slat')
    bevel_box(cx - W / 2 + .1, bottom - .6, zb - 1.05, cx + W / 2 - .1, bottom, zb + 1.05, 'blind', .1, 'bottom rail')
    for x in (cx - W / 3, cx + W / 3): box(x - .5, bottom, zb - .05, x + .5, top - 2, zb + .05, 'cord', 0, name='ladder tape')
    cyl((cx + W / 2 - 1.5, top - 2, zb + 1.3), (cx + W / 2 - 1.5, top - 26, zb + 1.3), .25, 'blind', 8, name='tilt wand')
    return save_fit('blinds__' + fixture[3:], size, s['thin'], s['out'], G, '2 in. faux wood blinds, white (interior finish schedule)', blend_name='blinds')


def attic_hatch():
    """Cendrex fire rated insulated access door 22 x 30 in. in a ceiling; ceiling at y = 1 (record top), door face down."""
    W, L = 22.0, 30.0
    bevel_box(-W / 2 - 1.0, .6, -L / 2 - 1.0, W / 2 + 1.0, .9, L / 2 + 1.0, 'fwhite', .08, 'flange')
    bevel_box(-W / 2, .2, -L / 2, W / 2, .62, L / 2, 'fwhite', .06, 'door panel')
    for z in (-L / 2 + 3, L / 2 - 3): bevel_box(-W / 2 - .6, .45, z - 1.2, -W / 2 - .1, .6, z + 1.2, 'ssteel', .03, 'hinge')
    lathe([(.55, 0), (.55, -.15), (.25, -.2)], (W / 2 - 2.5, .2, 0), 'ssteel', 14, 'y', 'cam lock')


def steel_door(W, H, T, two_panel, ext, sign=False, color='fwhite'):
    """A steel door in its frame on a wall: x along the wall, z out (ext side = +z)."""
    x0, x1 = -W / 2, W / 2; f = 2.0
    for a, b in ((x0 - f, x0), (x1, x1 + f)): bevel_box(a, 0, -T / 2 - .5, b, H + f, T / 2 + .5, 'ssteel' if color == 'ssteel' else color, .08, 'frame jamb')
    bevel_box(x0, H, -T / 2 - .5, x1, H + f, T / 2 + .5, color, .08, 'frame head')
    box(x0 + .1, .5, -T / 2 + .2, x1 - .1, H - .1, T / 2 - .2, color, 0, name='door')
    if two_panel:
        for sg in (1, -1):
            zf = sg * (T / 2 - .2)
            for ya, yb in ((9, 34), (42, H - 6)):
                loft([[(x0 + 5, ya, zf), (x1 - 5, ya, zf), (x1 - 5, yb, zf), (x0 + 5, yb, zf)], [(x0 + 6.5, ya + 1.5, zf + sg * .25), (x1 - 6.5, ya + 1.5, zf + sg * .25), (x1 - 6.5, yb - 1.5, zf + sg * .25), (x0 + 6.5, yb - 1.5, zf + sg * .25)]], color, 'raised panel', cap0=False)
    hx = x1 - 2.6
    for sg in (1, -1):
        zf = sg * (T / 2 - .2)
        lathe([(1.3, 0), (1.3, .15 * sg), (1.0, .3 * sg), (.45, .45 * sg), (.4, 1.0 * sg)], (hx, 36, zf), 'satin', 20, 'z', 'rose')
        tube([(hx, 36, zf + sg * .9), (hx, 36, zf + sg * 2.0), (hx - 4.5, 35.9, zf + sg * 2.1)], .32, 'satin', 10, 'lever')
    for y in (8, H / 2, H - 10): box(x0 - .1, y - 2, -.3, x0 + .1, y + 2, .3, 'ssteel', 0, name='hinge')
    if sign:
        zf = ext * (T / 2 - .2); a, b = sorted((zf, zf + ext * .3))
        bevel_box(-5, 56, a, 5, 63, b, 'sign_red', .05, 'riser room sign')


def garage_door(W, H):
    """Sectional garage door, 4 raised-panel sections, white; outside +z."""
    m = 'fwhite'; n = 4; h = H / n
    for k in range(n):
        y0 = k * h
        bevel_box(-W / 2, y0 + .05, -.9, W / 2, y0 + h - .05, .9, m, .15, 'section')
        cols = 8; pw = (W - 4) / cols
        for c in range(cols):
            x = -W / 2 + 2 + c * pw
            loft([[(x + .4, y0 + 2.2, .9), (x + pw - .4, y0 + 2.2, .9), (x + pw - .4, y0 + h - 2.2, .9), (x + .4, y0 + h - 2.2, .9)],
                  [(x + 1.4, y0 + 3.2, 1.15), (x + pw - 1.4, y0 + 3.2, 1.15), (x + pw - 1.4, y0 + h - 3.2, 1.15), (x + 1.4, y0 + h - 3.2, 1.15)]], m, 'panel', cap0=False)
    bevel_box(-6, 20, .9, 6, 22, 1.6, 'ssteel', .2, 'lift handle')
    box(-W / 2, -.2, -1.0, W / 2, .3, 1.0, 'rubber', 0, name='bottom seal')
    for x in (-W / 2 - 1.5, W / 2 + .2): box(x, 0, -2.5, x + 1.3, H, -1.0, 'ssteel', 0, name='track')


def disk_M():
    """RP Lighting 8556 motion sensor disk light, white, 9 in.; ceiling at y = 0."""
    lathe([(0, 0), (4.4, 0), (4.5, -.2), (4.5, -.9), (4.2, -1.2), (0, -1.2)], (0, 0, 0), 'mwhite', 40, 'y', 'housing')
    lathe([(0, -1.18), (3.9, -1.18), (3.7, -1.4), (0, -1.45)], (0, 0, 0), 'diffuser', 40, 'y', 'lens')
    lathe([(0, -1.45), (.7, -1.45), (.6, -1.9), (0, -2.0)], (0, 0, 0), 'mwhite', 16, 'y', 'motion sensor')


def pantry_shelves(L):
    """Five wire shelves, tops at 18 to 82 in.; back on the wall (z = 0), floor at y = 0."""
    for k in range(5): wire_shelf(L, False); shift(0, 16, 0)
    shift(0, 2, 0)


def draftstop(W, H, heel):
    """1/2 in. gypsum board gable W x H in. (x along, y up from the ceiling), heel in. high at the ends, with the
    opening for the 24 x 48 access door at the middle."""
    Z = W / 2; y = lambda x: heel + (H - heel) * (1 - abs(x) / Z); a = 13.4; t = .25
    prism_xy([(-Z, 0), (-a, 0), (-a, y(-a)), (-Z, heel)], -t, t, 'gyp', 'draftstop board')
    prism_xy([(a, 0), (Z, 0), (Z, heel), (a, y(a))], -t, t, 'gyp', 'draftstop board')
    prism_xy([(-a, 50.4), (a, 50.4), (a, y(a)), (0, H), (-a, y(-a))], -t, t, 'gyp', 'draftstop board')
    for x in np.arange(-Z + 48, Z, 48.0):      # board joints, taped
        if abs(x) > a + 2: box(x - 1, 0, -t - .03, x + 1, y(x) - .5, t + .03, 'dover', 0, name='taped joint')


def draftstop_door():
    """Cendrex PFI 24 x 48 access door in its 27 x 50 frame; x along the wall, y up from the ceiling, door face +z."""
    for a, b in ((-13.5, -12), (12, 13.5)): bevel_box(a, 0, -1.25, b, 50, 1.25, 'fwhite', .08, 'frame jamb')
    for a, b in ((0, 1), (49, 50)): bevel_box(-12, a, -1.25, 12, b, 1.25, 'fwhite', .08, 'frame head')
    bevel_box(-11.9, 1.05, .25, 11.9, 48.95, 1.25, 'fwhite', .1, 'door panel')
    bevel_box(-10.5, 2.5, -.6, 10.5, 47.5, .25, 'insul', .05, 'insulated core')
    cyl((-12.2, 1.2, 1.3), (-12.2, 48.8, 1.3), .25, 'ssteel', 10, name='piano hinge')
    lathe([(.75, 0), (.75, .2), (.55, .35), (.3, .4)], (9.5, 25, 1.25), 'ssteel', 18, 'z', 'slam latch')
    box(9.4, 24.6, 1.6, 9.6, 25.4, 1.7, 'gap', 0, name='key slot')


def text(body, size, x, y, z, m, flip=False, extr=.04):
    """Letters size in. tall (capitals), standing on a face at z, reading from +z (or from -z when flipped)."""
    cu = bpy.data.curves.new('t', 'FONT'); cu.body = body; cu.size = size / .72 * IN; cu.align_x = 'CENTER'; cu.align_y = 'CENTER'
    cu.extrude = extr * IN; cu.resolution_u = 2
    o = bpy.data.objects.new('t', cu); bpy.context.scene.collection.objects.link(o)
    o.location = (x * IN, -z * IN, y * IN); o.rotation_euler = (math.pi / 2, 0, math.pi if flip else 0); bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get())); t = bpy.data.objects.new('lettering', me)
    t.matrix_world = o.matrix_world.copy(); bpy.context.scene.collection.objects.link(t); me.materials.append(mat(m)); bpy.data.objects.remove(o)
    lib._parts.append(t)


def project_sign():
    """Habersham Row sign (C820): x along the sign, y up from grade, faces +z and -z."""
    for x in (-38.5, 38.5):
        bevel_box(x - 2.5, 0, -2.5, x + 2.5, 48, 2.5, 'pvc', .15, 'vinyl post')
        bevel_box(x - 2.8, 48, -2.8, x + 2.8, 48.8, 2.8, 'pvc', .2, 'post cap')
        cyl((x, 48.8, 0), (x, 49.2, 0), 1.0, 'pvc', 16, name='ball neck')
        lathe([(2.1 * math.sin(t), 2.1 * (1 - math.cos(t))) for t in np.linspace(0, math.pi, 13)], (x, 48.9, 0), 'pvc', 20, 'y', 'ball cap')
    bevel_box(-36, 20, -.375, 36, 47, .375, 'restful', .2, 'sign face')
    for s in (1, -1):
        zf = s * .4; fl = s < 0
        for a, b, c, d in ((-34, 44.6, 34, 44.85), (-34, 22.15, 34, 22.4), (-34, 22.15, -33.75, 44.85), (33.75, 22.15, 34, 44.85)):
            box(a, b, min(zf, zf + s * .03), c, d, max(zf, zf + s * .03), 'tinlizzie', 0, name='border line')
        text('HABERSHAM ROW', 5.375, 0, 38.8, zf + s * .02, 'tinlizzie', fl)
        box(-12, 34.1, min(zf, zf + s * .03), 12, 34.3, max(zf, zf + s * .03), 'tinlizzie', 0, name='rule')
        text('843-931-8072', 3.5, 0, 30.0, zf + s * .02, 'tinlizzie', fl)
        text('HABERSHAMROW.COM', 2.5, 0, 25.0, zf + s * .02, 'tinlizzie', fl)
    bevel_box(-22.5, 11.75, -.5, 22.5, 18, .5, 'pvc', .15, 'now leasing rider')
    for s in (1, -1): text('NOW LEASING', 3.875, 0, 14.9, s * .53, 'tinlizzie', s < 0)
    for x in (-18, 18):
        for k in range(3): lathe([(.0, 0), (.18, .0), (.18, .55), (0, .55)], (x, 18.05 + k * .65, 0), 'ssteel', 6, 'y', 'chain link')


def bullet_light():
    """Barn Light bullet spot light on a ground stake, aimed 40 deg up toward +z; grade at y = 0."""
    tube([(0, 0, -2), (0, 4.5, -2)], .35, 'mblack', 10, 'stake stem')
    lathe([(.7, 0), (.7, .8), (.45, 1.0)], (0, 4.2, -2), 'mblack', 14, 'y', 'knuckle')
    a = math.radians(40); d = np.array([0, math.sin(a), math.cos(a)]); p0 = np.array([0, 5.4, -2.0]) - d * 1.5
    cyl(tuple(p0), tuple(p0 + d * 5.0), 1.4, 'mblack', 20, name='bullet body')
    cyl(tuple(p0 - d * .3), tuple(p0), 1.0, 'mblack', 16, name='back cap')
    pe = p0 + d * 5.0; cyl(tuple(pe - d * .1), tuple(pe + d * .02), 1.2, 'lamp', 20, name='lens')
    up = np.array([0, math.cos(a), -math.sin(a)])
    ring = lambda c, r: [tuple(c + r * (math.cos(t) * np.array([1, 0, 0]) + math.sin(t) * up)) for t in np.linspace(0, math.pi, 13)]
    loft([ring(pe - d * .4, 1.45), ring(pe + d * 1.8, 1.45)], 'mblack', 'visor', close=False, cap0=False, cap1=False)


def run_new(E):
    t = 0
    sizes = {}
    for e in E:
        if e['category'] == 'deliveries': sizes.setdefault(e['fixture'], tuple(round(v / IN) for v in e['size']))
    for nm, (W, H, D) in sorted(sizes.items()):      # one model per kind, at the size of its first record (the viewer scales the rest)
        reset(); load(nm.split('_')[1], W, H, D); t += save(nm, W, H, D, 'Other models', 'Delivery on site: ' + nm.split('_')[1], blend_name='deliveries')
    for k in ('inspection', 'clean', 'punch'):
        reset(); marker(k); t += save(f'marker_{k}', 18.1, 51.2, 3.9, 'Other models', f'Schedule marker: {k}', blend_name='markers')
    reset(); grass_tuft(); lo, hi = bounds(); shift(-(lo[0] + hi[0]) / 2, -lo[1], -(lo[2] + hi[2]) / 2)
    t += save('grass_tuft', 9.5, 3.0, 9.5, 'Plants', 'Empire zoysia tuft: the grass blades the ground scatters on the sod (SiteGround)')
    reset(); robe_hook(); shift(0, 1.6, 0)      # the post at the record's middle height
    t += save('robe_hook', 1.6, 3.2, 2.4, G, 'Better Home Products Noe Valley robe hook, satin nickel (A1.0 plans)')
    for L in sorted({int(e['fixture'].split('_')[2]) for e in E if e.get('fixture', '').startswith('grab_bar_')}):
        reset(); grab_bar(L); t += save(f'grab_bar_{L}', L + 3, 3.2, 3.2, G, f'{L} in. stainless grab bar, 1 1/4 in., Type A units', blend_name='grab_bar')
    for nm in sorted({e['fixture'] for e in E if e.get('fixture', '').startswith('wire_mesh__')}):
        W, D = (int(v) for v in nm.split('__')[1].split('x')); reset(); wire_mesh(W, D)
        t += save(nm, W, .8, D, 'Other models', '6x6 W1.4xW1.4 welded wire mesh on chairs (slab)', blend_name='wire_mesh')
    for nm in sorted({e['fixture'] for e in E if e.get('fixture', '').startswith('pantry_shelves_')}):
        L = int(nm.split('_')[2]); reset(); pantry_shelves(L)
        t += save(nm, L, 83, 13.4, G, 'Pantry: five vinyl coated wire shelves, A6.0/A6.1 detail 14', blend_name='pantry_shelves')
    done = set()
    for e in E:
        if e['category'] == 'draftstops' and e['fixture'] not in done:
            done.add(e['fixture']); W, H, _ = (v / IN for v in e['size']); reset(); draftstop(W, H, e['heel'] / IN)
            t += save(e['fixture'], W, H, .5, G, 'Attic draftstop, 1/2 in. gypsum board (A4.0, A5.2 detail 6)', blend_name='draftstop')
    reset(); draftstop_door(); t += save('draftstop_door', 27, 50, 2.5, G, 'Cendrex PFI 24 x 48 1 hr draftstop access door (A4.0)')
    reset(); project_sign(); t += save('project_sign', 82, 53, 6.5, 'Other models', 'Habersham Row double-face project sign, C820')
    reset(); bullet_light(); lo, hi = bounds(); shift(0, -lo[1], -(lo[2] + hi[2]) / 2)
    t += save('bullet_light_S', 5, 10, 9, 'Light fixtures', 'Barn Light bullet spot light, type S (E5.1), black, on a stake')
    print('NEW models,', t, 'triangles')
    return t


IN_M = 1 / IN


def run():
    E = elements(); t = 0; seen = set()
    for e in E:      # blinds: one model for each window shape
        if e['category'] == 'windows' and e['fixture'] not in seen:
            seen.add(e['fixture']); reset(); t += blinds(e['fixture'], e['size'])
    for W in (60,):
        reset(); shower_door(W); t += save(f'hg-shower-door-{W}', W, 72, 3, G, 'Clear glass bypass shower door 70 in. x 60 in., chrome (finish schedule)', glass=True)
    reset(); shower_rod(58.25, False); t += save('shower_rod_straight', 58.25, 76.5, 4, G, '36 in. straight shower rod (Type A), chrome, curtain')
    reset(); shower_rod(57.0, True); t += save('shower_rod_curved', 57.0, 76.5, 8, G, '5 ft curved shower rod, chrome, curtain')
    for nm, f, W, H, D in (('paper_holder', paper_holder, 7.5, 2.6, 2.6), ('towel_bar_24', towel_bar, 28.5, 1.4, 3.0), ('towel_ring', towel_ring, 6.4, 8.0, 2.6)):
        reset(); f(); lo, hi = bounds(); shift(0, -lo[1], 0); t += save(nm, W, H, D, G, 'Better Home Products Noe Valley, satin nickel')
    for nm in sorted({e['fixture'] for e in E if e.get('fixture', '').startswith('wire_shelf_')}):
        L = int(nm.split('_')[2].rstrip('r')); rod = nm.endswith('r')
        reset(); wire_shelf(L, rod); lo, hi = bounds(); shift(0, -lo[1], 0)
        t += save(nm, L, hi[1] - lo[1], 13.4, G, 'Vinyl coated wire shelf' + (' with rod' if rod else '') + ', A6.0-A6.2', blend_name='wire_shelf')
    reset(); attic_hatch(); t += save('attic_hatch', 24, 1.0, 32, G, 'Cendrex fire rated insulated access door 22x30 (A5.5 d13)')
    reset(); disk_M(); lo, hi = bounds(); shift(0, -lo[1], 0); t += save('disk_light_M', 9, 2, 9, 'Light fixtures', 'RP Lighting 8556 motion sensor disk light (E5.1 type M)')
    # the last plain shapes the pipeline drew (hf- names), replaced in place; doors face away from their building's middle
    mid = {}
    for e in E: mid.setdefault(e['building'], []).append(e['center'])
    mid = {k: np.mean(v, 0) for k, v in mid.items()}
    for e in E:
        a = math.radians(e['rot_y']); d = np.array(e['center']) - mid[e['building']]; e['_out'] = 1 if d[0] * math.sin(a) + d[2] * math.cos(a) > 0 else -1
        f = e.get('fixture', ''); c = e['category']
        if f in seen or c not in ('struct_doors', 'garage_doors'): continue      # the riser room door: doors.py
        seen.add(f); reset(); s = e['size']
        if c == 'struct_doors':
            out = e.get('_out', 1); steel_door(36, 80, 1.75, False, out, color='ssteel'); lo, hi = bounds(); shift(0, -(lo[1] + hi[1]) / 2, 0)
            t += save_fit(f, s, 'z', out, G, 'Maintenance building door, steel, flush', blend_name='maintenance_door')
        else:
            out = e.get('_out', 1); garage_door(s[0] / IN, s[1] / IN); lo, hi = bounds(); shift(0, -(lo[1] + hi[1]) / 2, 0)
            t += save_fit(f, s, 'z', out, G, 'Sectional garage door, pre-finished white', blend_name='garage_door')
    print('FINISH-OUT models,', t, 'triangles')


def run_blinds():
    """Only the blinds whose model is missing (after windows changed shape)."""
    t = 0; seen = set()
    for e in elements():
        f = e.get('fixture', '')
        if e['category'] == 'windows' and f not in seen and not os.path.exists(os.path.join(lib.GLB, v2_name('blinds__' + f[3:]) + '.glb')): seen.add(f); reset(); t += blinds(f, e['size'])
    print('BLINDS', len(seen), 'models,', t, 'triangles')


if __name__ == '__main__':
    if '--' in sys.argv and 'blinds' in sys.argv[sys.argv.index('--') + 1:]: run_blinds(); sys.exit()
    if 'new' in sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else False: run_new(elements())
    else: run(); run_new(elements())
