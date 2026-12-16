"""Exact appliances and plumbing fixtures (see the note of each). blender -b -P fixtures.py [-- name ...]"""
import sys, os, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
import numpy as np
A, B = 'Appliances', 'Bath and kitchen fixtures'

def handle(p, q, off, r, m, axis='z'):
    """A bar pull from p to q standing off the door by off."""
    p, q = np.array(p, float), np.array(q, float); d = (q - p) / np.linalg.norm(q - p); o = np.array([0, 0, off])
    tube(curve([p, p + o * .75 + d * .3, p + o + d * 1.3, (p + q) / 2 + o, q + o - d * 1.3, q + o * .75 - d * .3, q], 5), r, m, 12, 'handle')

def logo(x, y, z, w, m='print'): box(x - w / 2, y - .12, z, x + w / 2, y + .12, z + .03, m, 0, name='logo')

def refrigerator():   # Frigidaire FFTR1821TS, 30 x 66-1/8 x 29-7/8, stainless doors, grey case
    D = 14.94; c = D - 3.2
    box(-14.9, 1.6, -D, 14.9, 65.6, c, 'steel_side', .3, name='case'); box(-14.7, .3, -D + 2, 14.7, 2.6, c - .5, 'black', .1, name='grille')
    for k in range(9): box(-13.5, .7 + k * .2, c - .5, 13.5, .78 + k * .2, c - .42, 'darkgrey', 0, name='louver')
    box(-14.8, 2.9, c, 14.8, 65.4, c + .35, 'rubber', 0, name='gasket')
    for y0, y1, n in ((2.8, 45.6, 'fresh food door'), (46.0, 65.5, 'freezer door')): box(-15, y0, c + .35, 15, y1, D, 'steel', .55, 4, n)
    for y0, y1 in ((24.5, 44.6), (47.0, 59.5)): handle((-13.2, y0, D), (-13.2, y1, D), 1.7, .42, 'steel')
    box(10.5, 65.4, c - 1, 14.6, 66.1, D - .6, 'steel_side', .2, name='hinge cover'); logo(11.2, 63.2, D, 3.2, 'grey')
    for x in (-13, 13): cyl((x - .5, .8, 9), (x + .5, .8, 9), .8, 'rubber', name='roller')
    save('refrigerator', 30, 66.125, 29.875, A, 'Frigidaire FFTR1821TS submittal')

def coil(x, z, r, y):
    lathe([(r + 1.0, .25), (r + .9, .33), (r + .55, .30), (r * .5, -.55), (.6, -.6)], (x, y, z), 'chrome', 32, name='drip pan', cap0=False)
    turns = 5 if r > 3.3 else 4; t = np.linspace(0, turns * 2 * math.pi, turns * 20); rr = r - (r - .75) * t / t[-1]
    tube(np.stack([x + rr * np.cos(t), np.full(len(t), y + .42), z + rr * np.sin(t)], 1), .19, 'coil', 6, 'coil element')

def range_(ada=False):   # Frigidaire FFEF3016VS, 46-9/16 x 29-7/8 x 25-3/4; accessible: front controls (FFEF/FFEG3051VS type)
    D = 12.875; c = D - 1.9; W = 14.94
    box(-W, 3.2, -D, W, 35.2, c, 'steel_side', .15, name='body'); box(-W + 1, 0, -D + 1, W - 1, 3.3, c - 2, 'black', 0, name='base')
    box(-W, 35.2, -D, W, 36.25, D - .2, 'black', .3, 3, 'cooktop')
    for x, z, r in ((-7.2, 5.2, 3.9), (7.2, 5.2, 3.0), (-7.2, -6, 3.0), (7.2, -6, 3.9)): coil(x, z, r, 36.0)
    box(-W, 3.4, c, W, 8.9, D, 'steel', .3, 3, 'storage drawer'); box(-9, 8.1, D - .1, 9, 8.6, D + .12, 'darkgrey', .05, name='drawer grip')
    box(-W, 9.2, c, W, 31.6 if ada else 34.3, D, 'steel', .35, 3, 'oven door'); y1 = 25.2
    box(-10.8, 14, D - .1, 10.8, y1, D + .06, 'gloss', .04, name='oven window'); box(-W + .05, 28.6 if not ada else 27, D - .05, W - .05, 34.2 if not ada else 31.5, D + .04, 'gloss', .03, name='door glass')
    y = 31.6 if not ada else 29.6; tube([(-13.2, y, D + 2), (13.2, y, D + 2)], .48, 'steel', 14, 'door handle')
    for x in (-12.4, 12.4): box(x - .5, y - .5, D, x + .5, y + .5, D + 2, 'steel', .15, name='handle post')
    if ada:
        box(-W, 31.9, c, W, 35.2, D + .4, 'steel', .3, 3, 'front control panel')
        for x in (-12, -9, 9, 12): lathe([(.95, 0), (.95, .25), (.78, .3), (.7, 1.1), (.6, 1.2)], (x, 33.6, D + .4), 'black', 20, 'z', 'knob')
        box(-4, 32.6, D + .35, 4, 34.6, D + .46, 'gloss', .03, name='display'); box(-1.2, 33.4, D + .46, 1.2, 34, D + .48, 'led', 0, name='clock')
    else:
        z0, z1 = -D, -D + 2.6; f = [(-W, 36.2, z0), (-W, 36.2, z1 + .7), (-W, 45.6, z1 - .6), (-W, 46.5, z1 - 1.5), (-W, 46.5, z0)]
        loft([f, [(-x, y, z) for x, y, z in f]], 'black', 'control panel', bevel=.2)
        tilt = lambda y: z1 + .7 - (y - 36.2) * 1.3 / 9.4
        for x in (-12.4, -9, 9, 12.4): lathe([(1.15, 0), (1.15, .12), (.92, .2), (.8, 1.1), (.68, 1.22)], (x, 41.6, tilt(41.6)), 'black', 20, 'z', 'knob'); box(x - .06, 41.6, tilt(41.6) + 1.2, x + .06, 42.2, tilt(41.6) + 1.26, 'print', 0, name='mark')
        box(-5.2, 39.4, tilt(44) - .3, 5.2, 44.1, tilt(39.4) + .05, 'gloss', .05, name='display'); box(-1.3, 42.1, tilt(39.4) + .05, 1.3, 42.9, tilt(39.4) + .07, 'led', 0, name='clock'); logo(0, 37.6, tilt(37.6), 3, 'print')
        for k in range(8): box(-4.4 + k * 1.1, 40.4, tilt(39.4) + .05, -3.7 + k * 1.1, 40.8, tilt(39.4) + .07, 'print', 0, name='key')
    save('range_ada' if ada else 'range', 29.875, 36.25, 25.75, A, 'Frigidaire ' + ('FFEG3051VS type, front controls' if ada else 'FFEF3016VS') + ' submittal')

def microwave():      # Frigidaire FFMV1846VS, 16-3/8 x 29-7/8 x 15-3/4
    D = 7.875; c = D - 1.6; W = 14.94
    box(-W, .4, -D, W, 16.37, c, 'steel_side', .12, name='case'); box(-W + .8, 0, -D + 1, W - .8, .5, c - .5, 'darkgrey', .05, name='grease filters')
    box(-W, .1, c, 9.1, 15.0, D, 'steel', .3, 3, 'door'); box(9.2, .1, c, W, 15.0, D, 'steel', .3, 3, 'control side')
    box(-12.9, 2.6, D - .1, 6.6, 12.3, D + .05, 'gloss', .04, name='window'); box(9.7, 1.6, D - .1, 14.4, 14.2, D + .05, 'gloss', .04, name='control panel')
    box(-W, 15.1, c - .3, W, 16.37, D - .25, 'steel', .12, name='vent trim')
    for k in range(14): box(-13.6 + k * 1.97, 15.5, D - .3, -12.2 + k * 1.97, 15.95, D - .22, 'black', 0, name='vent slot')
    handle((8.0, 1.6, D), (8.0, 13.6, D), 1.6, .42, 'steel'); box(10.9, 12.4, D + .05, 13.2, 13.2, D + .07, 'led', 0, name='clock'); logo(-3, 13.6, D, 2.8, 'grey')
    for i in range(3):
        for j in range(7): box(10.2 + i * 1.35, 2.6 + j * 1.3, D + .05, 11.0 + i * 1.35, 2.95 + j * 1.3, D + .07, 'print', 0, name='key')
    save('microwave', 29.875, 16.375, 15.75, A, 'Frigidaire FFMV1846VS submittal')

def dishwasher(ada=False):   # Frigidaire FFCD2413US, 24 x 33-1/2 to 35 x 25; accessible FFBD2420US (32 in high counter)
    H = 32 if ada else 34.4; D = 12.5; c = D - 2; W = 11.9
    box(-W, 3.5, -D, W, H, c, 'steel_side', .1, name='tub'); box(-W + .3, 0, -D + 2, W - .3, 4.2, c - 2.2, 'black', .1, name='toe kick'); box(-W, 4.2, c, W, 7.3, D - .9, 'black', .12, name='access panel')
    box(-W, 7.4, c, W, H - 4.6, D, 'steel', .3, 3, 'door'); box(-W, H - 4.5, c, W, H - .15, D + .1, 'black', .4, 3, 'console')
    box(-4.6, H - 4.4, D, 4.6, H - 2.7, D + .13, 'gap', .1, name='pocket handle'); box(-4.9, H - 2.75, D, 4.9, H - 2.4, D + .5, 'black', .15, name='handle lip')
    for k in range(5): box(5.6 + k * 1.1, H - 1.7, D + .1, 6.2 + k * 1.1, H - 1.4, D + .13, 'print', 0, name='button')
    logo(-.2, H - 1.4, D + .1, 2.6, 'print')
    for x in (-9, -3, 3, 9): cyl((x, 5.6, D - .95), (x, 5.6, D - .85), .16, 'grey', 8, name='screw')
    save('dishwasher_ada' if ada else 'dishwasher', 24, H, 25, A, 'Frigidaire ' + ('FFBD2420US' if ada else 'FFCD2413US') + ' submittal')

def console(W, D, y, top, title, knobs):
    z0 = -D; f = [(-W, y, z0), (-W, y, z0 + 6.2), (-W, y + 1.2, z0 + 6.0), (-W, top - 1, z0 + 3.4), (-W, top, z0 + 2.4), (-W, top, z0)]
    loft([[(s * W, b, c if s in (-1, 1) else c + .25) for _, b, c in f] for s in np.linspace(-1, 1, 9)], 'white', 'console', bevel=.35)
    t = lambda h: z0 + 6.25 - (h - y - 1.2) * 2.6 / (top - y - 2.2); m = (y + top) / 2
    p = [(-W + 2, m - 1.7), (W - 2, m - 1.7), (W - 2, m + 1.7), (-W + 2, m + 1.7)]; loft([[(a, b, t(b) + e) for a, b in p] for e in (-.1, .06)], 'grey', 'control band')
    for x, r in knobs: lathe([(r * 1.25, 0), (r * 1.25, .15), (r, .25), (r * .85, 1.1), (r * .7, 1.2)], (x, m, t(m) + .05), 'white', 24, 'z', 'knob'); lathe([(r * 1.45, 0), (r * 1.45, .08)], (x, m, t(m) + .05), 'print', 24, 'z', 'dial')
    for k in range(4): box(-W + 8.5 + k * 1.3, m - .2, t(m) + .05, -W + 9 + k * 1.3, m + .2, t(m) + .1, 'darkgrey', 0, name='light')

def washer():         # Amana NTW4516FW, 27-1/2 x 42 x 27, white
    W = 13.75; D = 13.5; box(-W, 1, -D, W, 36, D, 'white', .9, 4, 'cabinet'); box(-W + 1, 0, -D + 1, W - 1, 1.2, D - 1, 'black', .1, name='base')
    box(-W + .1, 36.05, -D + .1, W - .1, 36.9, D - .1, 'white', .4, 3, 'top'); box(-W + 2.4, 36.85, -D + 7, W - 2.4, 37.35, D - .8, 'white', .5, 4, 'lid'); box(-3, 36.95, D - 1, 3, 37.25, D - .3, 'grey', .1, name='lid grip')
    console(W, D, 36.6, 42, 'washer', [(-9.5, .8), (6.5, 1.35), (10.3, .8)]); logo(0, 33.4, D, 3.4, 'grey')
    for s in (-1, 1):
        R = [sup(0, 0, 0, 9.4 - e, 13.5 - e, 4, 28) for e in (0, .5)]; loft([[(s * (W + o), 18 + z, x) for x, _, z in r] for r, o in zip(R, (-.05, .12))], 'white', 'side panel emboss')
    save('washer', 27.5, 42, 27, A, 'Amana NTW4516FW submittal')

def dryer():          # Amana NED4655EW, 29 x 43-3/8 x 27-3/4, white, side-hinged door
    W = 14.5; D = 13.875; box(-W, 1, -D, W, 36, D - .9, 'white', .7, 4, 'cabinet'); box(-W, 5.5, D - 1.2, W, 35.9, D - .2, 'white', .5, 3, 'front'); box(-W, 1, D - 1.2, W, 5.3, D - .3, 'white', .4, 3, 'toe panel')
    box(-W + .1, 36.05, -D + .1, W - .1, 37, D - .2, 'white', .4, 3, 'top'); console(W, D, 36.9, 43.375, 'dryer', [(-9.5, .8), (7.5, 1.4)])
    r0 = sup(0, 0, 0, 10.6, 8.8, 4.5, 36); r1 = sup(0, 0, 0, 10.2, 8.4, 4.5, 36); loft([[(x, 21.5 + z, D - .2 + o) for x, _, z in r] for r, o in ((sup(0, 0, 0, 10.9, 9.1, 4.5, 36), 0), (r0, .25), (r0, .8), (r1, 1.15))], 'white', 'door')
    box(-10, 18.6, D + .9, -8.8, 24.4, D + 1.05, 'grey', .3, name='door grip'); logo(0, 33.4, D - .2, 3.4, 'grey')
    save('dryer', 29, 43.375, 27.75, A, 'Amana NED4655EW submittal')

def front_load(name):  # Electrolux EFLW317TIW / EFDE317TIW, 38 x 27 x 31-5/8, white, accessible apartments
    W = 13.5; D = 15.8; box(-W, .8, -D, W, 38, D - 1.5, 'white', .9, 4, 'cabinet'); box(-W, 6, D - 2, W, 37.8, D - .7, 'white', .9, 4, 'front'); box(-W + .3, .5, D - 3, W - .3, 5.8, D - 1.1, 'white', .4, name='toe panel')
    c = (0, 19, D - .7); lathe([(10.2, 0), (10.2, .5), (9.7, 1.1), (8.3, 1.4), (7.6, 1.0)], c, 'white', 40, 'z', 'door ring'); lathe([(7.6, 1.0), (7.0, 1.5), (5.2, 2.1), (0.2, 2.5)], c, 'gloss', 40, 'z', 'door glass', cap0=False)
    box(-12.6, 33.2, D - .75, 12.6, 37, D - .6, 'grey', .2, name='control band'); lathe([(1.5, 0), (1.4, .7), (1.2, .85)], (0, 35.1, D - .65), 'chrome', 28, 'z', 'dial'); box(3, 34.5, D - .62, 6, 35.8, D - .57, 'gloss', .05, name='display'); box(-12.2, 33.6, D - .62, -5.4, 36.6, D - .5, 'white', .2, name='dispenser')
    save(name, 27, 38, 31.625, A, 'Electrolux 317 series submittal, accessible apartments')

def hood():           # Broan F403004, 30 x 6 x 17.5, stainless, accessible apartments
    f = [(-15, 0, -8.75), (-15, 0, 8.75), (-15, 2.2, 8.75), (-15, 6, 6.2), (-15, 6, -8.75)]; loft([f, [(-x, y, z) for x, y, z in f]], 'steel', 'shell', bevel=.15)
    box(-10, -.05, -6, 2, .05, 5.5, 'grey', 0, name='filter'); box(5, -.08, -3, 12, .05, 3, 'led', 0, name='lamp lens')
    for x in (9.5, 12): box(x - .6, .7, 8.7, x + .6, 1.5, 8.9, 'black', .06, name='switch')
    save('range_hood', 30, 6, 17.5, A, 'Broan F403004 submittal')

def toilet(ada=False):   # ProFlo PF1501WH (PF1503WH accessible) bowl, PF6112WH tank, PFTSWEC2000 seat
    rim = 16.4 if ada else 14.6; D = 28; z0 = -14; n = 36; cz = 2.6          # bowl: center of the rim opening
    R = [(0, -2.4, 4.6, 8.2, 8.8, 3.2), (1.1, -2.4, 4.5, 8.0, 8.5, 3.0), (3.5, -2.5, 3.9, 7.4, 6.8, 2.6), (6.5, -1.6, 4.1, 7.6, 7.2, 2.4), (9, -.4, 5.2, 8.0, 9.0, 2.2), (11.5, 1, 6.6, 8.8, 11.0, 2.2), (13.4, 2, 7.2, 9.4, 11.6, 2.2), (14.2, 2.2, 7.35, 9.6, 11.75, 2.2), (14.6, 2.2, 7.2, 9.4, 11.6, 2.2)]
    k = rim / 14.6; S = [sup(0, y * k, z, a, b, e, n, bf) for y, z, a, b, bf, e in R]
    inner = [sup(0, rim, 2.6, 5.4, 6.4, 2.1, n, 8.7), sup(0, rim - .9, 2.6, 5.6, 6.6, 2.1, n, 8.9), sup(0, rim - 3.5, 2.4, 5.0, 5.8, 2.1, n, 7.6), sup(0, rim - 6.5, 1.2, 3.2, 3.8, 2, n, 4.6)]
    loft(S + inner, 'porcelain', 'bowl', smooth=60); loft([sup(0, rim - 5.7, 1.2, 3.9, 4.5, 2, n, 5.4), sup(0, rim - 5.65, 1.2, 3.8, 4.4, 2, n, 5.3)], 'tank', 'water')
    loft([sup(0, rim - 3.2, -9.2, 5.2, 4.2, 4, n), sup(0, rim, -9.2, 6.6, 4.4, 4, n), sup(0, rim + .5, -9.2, 6.6, 4.4, 4, n)], 'porcelain', 'tank deck', smooth=50)
    T = [(rim + .5, 7.4, 3.4), (rim + 1.4, 8.0, 3.8), (rim + 12.2, 8.65, 4.15)]; loft([sup(0, y, -9.6, a, b, 7, n) for y, a, b in T], 'porcelain', 'tank', smooth=50)
    y = rim + 12.2; loft([sup(0, y + h, -9.6, a, b, 7, n) for h, a, b in ((0, 8.9, 4.4), (.25, 9.0, 4.5), (1.1, 9.0, 4.5), (1.5, 8.6, 4.1))], 'porcelain', 'tank lid', smooth=50)
    cyl((-6.3, rim + 10.3, -5.6), (-6.3, rim + 10.3, -5.0), .55, 'chrome', name='lever base'); tube([(-6.3, rim + 10.3, -4.9), (-4.6, rim + 10.2, -4.7), (-3.2, rim + 9.9, -4.75)], [.3, .26, .36], 'chrome', 10, 'trip lever')
    ring = lambda y, o: sup(0, y, 2.3, 7.3 + o, 8.9 + o, 2.2, n, 11.5 + o)
    loft([ring(rim + .12, 0), ring(rim + .75, .05), ring(rim + .85, -.2)], 'white', 'seat', smooth=50); loft([ring(rim + .9, -.1), ring(rim + 1.35, -.02), ring(rim + 1.6, -.5), sup(0, rim + 1.75, 2.3, 4.5, 5.5, 2.2, n, 7.5)], 'white', 'seat cover', smooth=50)
    for x in (-2.8, 2.8): box(x - .8, rim + .1, -6.9, x + .8, rim + 1.3, -5.6, 'white', .3, 3, 'hinge')
    for x in (-4.6, 4.6): lathe([(.65, 0), (.6, .5), (.3, .8)], (x, .9, -2.5), 'white', 14, name='bolt cap')
    tube(curve([(-7, 6.5, -13.6), (-7, 6.5, -11.8), (-7.2, 9, -11), (-6.3, rim + .6, -10)]), .2, 'chrome', 8, 'supply'); cyl((-7, 6.5, -13.9), (-7, 6.5, -13.7), 1.1, 'chrome', name='escutcheon'); tube([(-7, 6.5, -12.3), (-8.1, 6.5, -12.0)], .35, 'chrome', 10, 'stop handle')
    save('toilet_ada' if ada else 'toilet', 18, rim + 13.7, D, B, 'ProFlo ' + ('PF1503WH' if ada else 'PF1501WH') + ' / PF6112WH submittal')

def bowl(W, D, H, depth, m, r=6, name='bowl', x=0, taper=.8, cz=0):
    a, b = W / 2, D / 2; R = [sup(x, H, cz, a, b, r, 36), sup(x, H - .2, cz, a - .5, b - .5, r, 36), sup(x, H - depth * .6, cz, a - .5 - taper * .4, b - .5 - taper * .4, r, 36), sup(x, H - depth * .93, cz, a - .8 - taper, b - .8 - taper, r * .8, 36), sup(x, H - depth, cz, a - 2 - taper, b - 2 - taper, r * .6, 36), sup(x, H - depth - .12, cz, 1.6, 1.6, 2, 36)]
    loft(R, m, name, cap0=False, smooth=50); lathe([(2.0, 0), (1.9, .1), (1.2, .02), (1.1, -.25), (.1, -.25)], (x, H - depth, cz), 'chrome', 24, name='drain', cap0=False)

def kitchen_faucet(x, z, y):   # Pfister Pfirst G529-PF2C pull-down, 16-1/8 high, 9-1/16 reach, chrome
    lathe([(1.2, 0), (1.15, .25), (.85, .4), (.8, 3.4), (.7, 3.8), (.55, 5)], (x, y, z), 'chrome', 20, name='faucet body')
    a = np.linspace(0, math.pi * 1.04, 16); p = [(x, y + 4.5, z), (x, y + 8, z)] + [(x, y + 11.6 + 4.1 * math.sin(t), z + 4.5 - 4.5 * math.cos(t)) for t in a]; tube(p, .48, 'chrome', 14, 'spout')
    e = np.array(p[-1]); cyl(e, e + [0, -1.1, -.05], .62, 'chrome', name='spray collar'); cyl(e + [0, -1.1, -.05], e + [0, -4.2, -.2], .62, 'chrome', r2=.85, name='spray head'); cyl(e + [0, -4.2, -.2], e + [0, -4.35, -.2], .72, 'darkgrey', name='spray face')
    cyl((x + .5, y + 2.3, z), (x + 1.7, y + 2.3, z), .55, 'chrome', name='valve'); tube([(x + 1.4, y + 2.4, z), (x + 1.8, y + 3.5, z + .6), (x + 2.0, y + 5.2, z + 1.2)], [.28, .24, .3], 'chrome', 10, 'lever')

def sink_kitchen(W=30, D=15.7):   # undermount double bowl, stainless, with the Pfister Pfirst faucet behind it
    H = 9; w = W / 2 - .6
    for s in (-1, 1): bowl(w, D, H - .1, 8.6, 'basin', 9, 'basin', s * (W / 2 - w / 2 - .02))
    box(-.7, H - .9, -D / 2, .7, H - .12, D / 2, 'basin', .2, name='divider'); kitchen_faucet(0, -D / 2 - 1.9, H + .2)
    save('sink_kitchen', W, H, D, B, 'Undermount stainless sink of the plans; Pfister G529-PF2C faucet submittal')

def sink_lav():       # undermount china lavatory, Pfister Brislin LG48-BI0C centerset, chrome
    W, D, H = 18, 12, 6; bowl(W + .4, D + .4, H - .05, 5.6, 'porcelain', 4.5, 'basin', taper=1.6); y = H + .2; z = -D / 2 - 2.2
    loft([sup(0, y + h, z, a, b, 3, 28) for h, a, b in ((0, 3, 1.0), (.45, 2.95, .95), (.6, 2.75, .8))], 'chrome', 'faucet base', smooth=50)
    a = np.linspace(0, math.pi * .95, 12); tube([(0, y + .5, z), (0, y + 3, z)] + [(0, y + 4.6 + 2 * math.sin(t), z + 2 - 2 * math.cos(t)) for t in a], np.linspace(.55, .45, 14), 'chrome', 14, 'spout')
    for s in (-1, 1): lathe([(.85, 0), (.75, .3), (.7, 1.6), (.5, 1.8)], (2 * s, y + .5, z), 'chrome', 18, name='handle hub'); box(min(1.8 * s, 4.1 * s), y + 2.0, z - .35, max(1.8 * s, 4.1 * s), y + 2.35, z + .35, 'chrome', .12, name='lever')
    save('sink_lav', W, H, D, B, 'China undermount lavatory; Pfister LG48-BI0C faucet submittal')

def trim(xw, y_valve, y_head, z, spout=None):
    """Pfister Bronson trim on the end wall at x = xw, pointing to -x."""
    loft([[(xw - o, y_valve + b, z + a) for a, _, b in sup(0, 0, 0, q, q, 7, 28)] for q, o in ((3.55, 0), (3.5, .25), (3.2, .4))], 'chrome', 'valve plate', smooth=50)
    cyl((xw - .3, y_valve, z), (xw - 2.4, y_valve, z), 1.0, 'chrome', r2=.8, name='valve hub'); tube([(xw - 2.4, y_valve + .2, z), (xw - 2.9, y_valve - 1.4, z), (xw - 3.6, y_valve - 3.4, z)], [.5, .4, .45], 'chrome', 10, 'valve lever')
    lathe([(1.1, 0), (.9, -.4), (.4, -.5)], (xw, y_head, z), 'chrome', 20, 'x', 'shower flange'); tube(curve([(xw, y_head, z), (xw - 2, y_head + .3, z), (xw - 4.8, y_head - 1.6, z)]), .33, 'chrome', 10, 'shower arm')
    c = np.array([xw - 5.6, y_head - 2.6, z]); d = np.array([-.55, -.83, 0]); u = np.array([.83, -.55, 0])
    loft([[tuple(c + d * o + u * a + np.array([0, 0, 1]) * b) for a, _, b in sup(0, 0, 0, q, q, 7, 28)] for q, o in ((.8, -.9), (2.8, -.1), (3.0, .2), (2.9, .4))], 'chrome', 'shower head', smooth=50)
    if spout: loft([[(xw - o, spout - dr + b, z + a) for a, _, b in sup(0, 0, 0, q, q * .95, 5, 20)] for q, o, dr in ((1.3, 0, 0), (1.15, 2.5, .1), (1.1, 4.6, .4), (.8, 5.5, .8))], 'chrome', 'tub spout', smooth=50)

def wall_set(W, D, H, base, shelves, left):
    """Vikrell three-wall set: back and ends with soft corners, a top cap and molded corner shelves; open to +z."""
    t = 1.4; x, z0, z1 = W / 2, -D / 2, D / 2; q = 2.6; n = 6; arc = lambda cx, r, a0, a1: [(cx + r * math.cos(a), z0 + t + q - 0 + r * math.sin(a)) for a in np.linspace(a0, a1, n)]
    inn = [(-x + t, z1 - .6)] + arc(-x + t + q, q, math.pi, 1.5 * math.pi) + arc(x - t - q, q, 1.5 * math.pi, 2 * math.pi) + [(x - t, z1 - .6)]
    out = [(-x, z1 - .6)] + [(-x, z0)] * n + [(x, z0)] * n + [(x, z1 - .6)]
    loft([[(a, y, b) for a, b in p] for p, y in ((inn, base), (inn, H - .5), ([(a * 1.006, b) for a, b in inn], H), (out, H))], 'acrylic', 'wall set', close=False, cap0=False, cap1=False, smooth=30)
    for s in (-1, 1): box(min(s * x, s * (x - t - .5)), base, z1 - 1.2, max(s * x, s * (x - t - .5)), H, z1, 'acrylic', .5, 4, 'front flange')
    for y in shelves:
        s = 1 if left else -1; c = (s * (x - t), z0 + t); R = 7.5
        loft([[(c[0], y + o, c[1])] + [(c[0] - s * r * math.cos(a), y + o, c[1] + r * math.sin(a)) for a in np.linspace(0, math.pi / 2, 10)] for r, o in ((R - 3, -1.8), (R, -.4), (R, 0), (R - .5, .12))], 'acrylic', 'corner shelf', smooth=50)
    for y in (base + (H - base) * .30, base + (H - base) * .62): box(-x + 6, y, z0 + t - .05, x - 6, y + .25, z0 + t + .22, 'acrylic', .1, name='molded ledge')

def tub_shower(left=False):   # Sterling Performa 2 71340122, 60 x 29 x 75-1/2, right drain (or mirrored); Pfister Bronson LG89-8BSC
    W, D, H = 60, 29, 75.5; h = 17.5; n = 44
    O = [sup(0, h - .6, 0, W / 2, D / 2, 40, n), sup(0, h, 0, W / 2 - .3, D / 2 - .3, 30, n), sup(0, h, .2, 26.2, 10.6, 7, n), sup(0, h - 1.2, .2, 25.6, 10.0, 7, n), sup(1.0, h - 9, .2, 23.5, 9.2, 5, n), sup(1.6, h - 13, .2, 21.5, 8.2, 4.2, n), sup(2, h - 13.8, .2, 18.5, 6.2, 3.6, n)]
    loft(O, 'acrylic', 'tub', cap0=False, smooth=50)
    ap = [(0, D / 2 - 1.0), (1, D / 2 - .7), (h - 3.2, D / 2 - .25), (h - 1.6, D / 2 - .05), (h - .5, D / 2)]; loft([[(s * W / 2, y, z) for y, z in ap] for s in (-1, 1)], 'acrylic', 'apron', close=False, cap0=False, cap1=False, smooth=50)
    lathe([(1.5, 0), (1.4, .12), (.2, .05)], (19, h - 13.7, .2), 'chrome', 20, name='drain'); lathe([(1.6, 0), (1.5, -.3), (.3, -.45)], (25.1, h - 5, .2), 'chrome', 20, 'x', 'overflow')
    wall_set(W, D, H, h - .1, (34, 46, 58), False); trim(W / 2 - 1.4, 34, 72.5, 0, 23)
    if left: mirror_x()
    save('tub_shower_l' if left else 'tub_shower', W, H, D, B, 'Sterling Performa 2 71340122 and Pfister LG89-8BSC submittals')

def shower(left=False):       # Sterling Medley 72480100, 60 x 36, center drain; Pfister Bronson LG89-7BSC
    W, D, H = 60, 36, 76; n = 40
    loft([sup(0, 0, 0, W / 2, D / 2, 40, n), sup(0, 3.1, 0, W / 2, D / 2, 40, n), sup(0, 3.5, 0, W / 2 - .4, D / 2 - .4, 30, n), sup(0, 3.5, -.2, W / 2 - 2.4, D / 2 - 3, 12, n), sup(0, 1.9, -.2, W / 2 - 3.4, D / 2 - 4, 9, n), sup(0, 1.4, 0, 2.4, 2.4, 2, n)], 'acrylic', 'shower base', smooth=50)
    lathe([(2.2, 0), (2.1, .15), (.2, .1)], (0, 1.4, 0), 'chrome', 24, name='drain'); wall_set(W, D, H, 3.4, (36, 48, 60), False); trim(W / 2 - 1.4, 44, 74, 0)
    if left: mirror_x()
    save('shower_l' if left else 'shower', W, H, D, B, 'Sterling Medley 72480100 and Pfister LG89-7BSC submittals')

def shower_ada(left=False):   # Sterling 62070115 roll-in, 63-1/4 x 39-3/8, seat, grab bars; Pfister hand shower on a slide bar
    W, D, H = 63.25, 39.375, 76; n = 40
    loft([sup(0, 0, 0, W / 2, D / 2, 40, n), sup(0, .4, 0, W / 2, D / 2, 40, n), sup(0, .5, 0, W / 2 - 1, D / 2 - 1, 20, n), sup(0, .2, 0, 2.6, 2.6, 2, n)], 'acrylic', 'shower base', smooth=50)
    lathe([(2.4, 0), (2.3, .15), (.2, .1)], (0, .2, 0), 'chrome', 24, name='drain'); wall_set(W, D, H, .5, (), False); trim(W / 2 - 1.4, 40, 74, 0); y = 34; z = -D / 2 + 1.4; x = W / 2 - 1.4
    tube(curve([(-x + 22, y, z), (-x + 22.5, y, z + 1.5), (-x + 25, y, z + 2), (x - 4, y, z + 2), (x - 2, y, z + 4), (x - 2, y, D / 2 - 5), (x - 1.5, y, D / 2 - 3.4), (x, y, D / 2 - 3)], 5), .625, 'steel', 12, 'grab bar')
    box(-x, 17.3, -D / 2 + 2, -x + 16, 18.5, D / 2 - 8, 'white', .4, 3, 'fold-down seat'); tube([(x - 1.6, 38, 9), (x - 1.6, 70, 9)], .45, 'chrome', 12, 'slide bar')
    for q in (39, 69): cyl((x, q, 9), (x - 2, q, 9), .7, 'chrome', name='bar mount')
    cyl((x - 2.2, 60, 9), (x - 4.8, 66, 9), .5, 'chrome', r2=.6, name='hand shower'); cyl((x - 4.4, 66.4, 9), (x - 6.2, 64.8, 9), 1.9, 'chrome', name='hand shower face'); tube(curve([(x - 2.2, 60, 9), (x - 3.5, 45, 10), (x - 3, 30, 7), (x - 1.5, 38, 4), (x, 42, 3)]), .25, 'chrome', 8, 'hose')
    if left: mirror_x()
    save('shower_ada_l' if left else 'shower_ada', W, H, D, B, 'Sterling 62070115 submittal')

def water_heater():   # Bradford White RE240L6, 40 gal lowboy electric
    r = 11; H = 31.5; lathe([(r - .3, 0), (r, .4), (r, 28.8), (r - .4, 29.4), (r - 2, 29.7), (.2, 29.9)], (0, 0, 0), 'tank', 40, name='jacket'); lathe([(r + 1.6, 0), (r + 1.7, 1.6), (r + 1.5, 1.6), (r + 1.4, .1), (r, .1)], (0, 0, 0), 'grey', 40, name='drain pan', cap1=False)
    for x, m in ((-4, 'copper'), (4, 'copper')): cyl((x, 29.6, 0), (x, 31.0, 0), .75, 'brass', name='nipple'); cyl((x, 31, 0), (x, 38, 0), .42, m, name='pipe')
    for y in (7, 21): loft([[(a, y + b, math.sqrt(max((r + o) ** 2 - a * a, 0))) for a, _, b in sup(0, 0, 0, 2.3, 3.2, 8, 28)] for o in (.02, .25)], 'grey', 'element cover', smooth=50)
    loft([[(a + 6.2, 14 + b, math.sqrt(max((r + .05) ** 2 - (a + 6.2) ** 2, 0)) + o) for a, _, b in sup(0, 0, 0, 2, 4.2, 12, 24)] for o in (0, .28)], 'label', 'label'); cyl((-3.5, 3, r - .8), (-3.8, 3, r + 1.2), .5, 'brass', name='drain valve')
    cyl((r - .2, 25, 0), (r + 1.4, 25, 0), .6, 'brass', name='relief valve'); tube([(r + 1.2, 25, 0), (r + 1.2, 3, 0)], .42, 'copper', 10, 'relief pipe'); box(-2, 29.4, 5, 2, 31, 8, 'grey', .2, name='junction box')
    save('water_heater', 22, H, 22, B, 'Bradford White RE240L6 submittal')

ALL = dict(refrigerator=refrigerator, range=range_, range_ada=lambda: range_(True), microwave=microwave, dishwasher=dishwasher, dishwasher_ada=lambda: dishwasher(True), washer=washer, dryer=dryer, washer_ada=lambda: front_load('washer_ada'), dryer_ada=lambda: front_load('dryer_ada'),
           range_hood=hood, toilet=toilet, toilet_ada=lambda: toilet(True), sink_kitchen=sink_kitchen, sink_lav=sink_lav, tub_shower=tub_shower, tub_shower_l=lambda: tub_shower(True), shower=shower, shower_l=lambda: shower(True), shower_ada=shower_ada, shower_ada_l=lambda: shower_ada(True), water_heater=water_heater)
if __name__ == '__main__':
    want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    for k, f in ALL.items():
        if not want or k in want: reset(); f()
