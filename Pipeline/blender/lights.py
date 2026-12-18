"""Light fixtures and ceiling fans in fine detail, by type on the lighting fixture schedule (E5.1 of every building).

A  Canarm outdoor lantern, 6-1/2 W x 9-1/4 H x 7-3/4 D in., black, clear glass, LED (entry 78 in. to center; patio
   centered 8 in. over the door).
C  Canarm Cedar vanity light IVL762A04BKN, 4 lights, 32 in., matte black and brushed nickel, clear glass shades
   pointing down.
L  Canarm 6 in. LED disk, white, 1000 lm.
P  Canarm Joni pendant IPL759A01BN, one light, matte white metal shade, brushed nickel canopy and stem; bottom
   36 in. over the counter.
Q  Melissa Lighting U8176 wall lantern, 3 lights (finish to be selected by the owner: black shown).
T  Canarm Hudson IT517A04BN, 4-light track 29 in., brushed nickel.
WP Westgate LWA-50 LED wall pack, bronze.   WP1 ILP VWS2 LED wall pack, bronze (finish to be selected).
X  Sure-Lites SEL50 emergency light, white, two round heads.
H  Kichler Basics Pro Premier 52 in. fan 330016WH, white, 5 blades, no light; 12 in. or 4 in. down rod where
   E5.1 lists one, else close to the ceiling.
Each model replaces the shape the pipeline drew for that record (hf- names, mep.py), or the can_light model.
blender -b -P lights.py [-- type ...]
"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *

G = 'Light fixtures'
M.update(glasslit=((.74, .77, .76), .06, 0, .5), bulb=((1, .94, .80), .2, 0, 1))


def wall_fit(name, size, d, note, blend):
    """The model was built on a wall at z = 0 facing +z: put its back on the record's wall side, centered."""
    thin, out = ('x', 1 if d[0] > 0 else -1) if abs(d[0]) > .5 else ('z', 1 if d[1] > 0 else -1)
    S = size[0] if thin == 'x' else size[2]; lo, hi = bounds()
    shift(-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -S / 2 / IN - lo[2])
    return save_fit(name, size, thin, out, G, note, blend_name=blend)


def ceiling_fit(name, size, note, blend):
    """The model hangs from a ceiling at y = 0: put the ceiling at the record's top, centered."""
    lo, hi = bounds(); shift(-(lo[0] + hi[0]) / 2, size[1] / 2 / IN - hi[1], -(lo[2] + hi[2]) / 2)
    return save_fit(name, size, 'z', 1, G, note, blend_name=blend)


# --- the fixtures, built on their wall (z = 0, out +z) or hanging from the ceiling (y = 0, down -y) ---

def lantern_A():
    w, h, d = 6.5, 9.25, 7.75; m = 'mblack'
    bevel_box(-2.2, -3.4, 0, 2.2, 3.4, .55, m, .15, 'backplate')
    tube(curve([(0, .3, .5), (0, .3, 1.6), (0, .9, d - w + .6)], 4), .35, m, 10, 'arm')
    z0, z1 = d - w, d; x0, x1 = -w / 2, w / 2; yb, yt = -h / 2, h / 2 - 1.4
    bevel_box(x0 - .2, yb, z0 - .2, x1 + .2, yb + .8, z1 + .2, m, .12, 'base')
    for x in (x0, x1 - .45):
        for z in (z0, z1 - .45): bevel_box(x, yb + .8, z, x + .45, yt, z + .45, m, .05, 'post')
    for a in ((x0 + .45, x1 - .45, z1 - .3, z1 - .2), (x0 + .45, x1 - .45, z0 + .2, z0 + .3)): box(a[0], yb + .8, a[2], a[1], yt, a[3], 'glasslit', 0, name='glass')
    for a in ((x0 + .2, x0 + .3), (x1 - .3, x1 - .2)): box(a[0], yb + .8, z0 + .45, a[1], yt, z1 - .45, 'glasslit', 0, name='glass')
    bevel_box(x0 - .3, yt, z0 - .3, x1 + .3, yt + .5, z1 + .3, m, .1, 'top band')
    c = (0, yt + .5, (z0 + z1) / 2)
    loft([[(x0 - .3, yt + .5, z0 - .3), (x1 + .3, yt + .5, z0 - .3), (x1 + .3, yt + .5, z1 + .3), (x0 + -.3, yt + .5, z1 + .3)], [(-.9, h / 2 - .1, c[2] - .9), (.9, h / 2 - .1, c[2] - .9), (.9, h / 2 - .1, c[2] + .9), (-.9, h / 2 - .1, c[2] + .9)]], m, 'roof')
    lathe([(.35, 0), (.35, .1), (0, .15)], (0, yb + .8, c[2]), m, 12, 'y', 'socket cup')
    cyl((0, yb + .8, c[2]), (0, yb + 2.2, c[2]), .55, m, 12, name='socket'); lathe([(.0, 0), (1.0, .4), (1.2, 1.4), (.9, 2.6), (0, 3.0)], (0, yb + 2.2, c[2]), 'bulb', 16, 'y', 'LED bulb')


def lantern_Q():
    w, h, d = 9.0, 17.0, 10.0; m = 'mblack'
    bevel_box(-2.6, -5.5, 0, 2.6, 5.5, .7, m, .2, 'backplate')
    tube(curve([(0, -2, .6), (0, -2, 2.5), (0, -3.6, d - w + 1)], 4), .45, m, 10, 'arm')
    z0, z1 = d - w + .5, d; x0, x1 = -w / 2 + .5, w / 2 - .5; yb, yt = -h / 2 + 2.4, h / 2 - 4.2
    loft([[(-1.0, -h / 2, (z0 + z1) / 2 - 1.0), (1.0, -h / 2, (z0 + z1) / 2 - 1.0), (1.0, -h / 2, (z0 + z1) / 2 + 1.0), (-1.0, -h / 2, (z0 + z1) / 2 + 1.0)],
          [(x0 + .4, yb, z0 + .4), (x1 - .4, yb, z0 + .4), (x1 - .4, yb, z1 - .4), (x0 + .4, yb, z1 - .4)]], m, 'bottom')
    for x in (x0, x1 - .55):
        for z in (z0, z1 - .55): bevel_box(x, yb, z, x + .55, yt, z + .55, m, .06, 'post')
    box(x0 + .55, yb, z1 - .35, x1 - .55, yt, z1 - .25, 'glasslit', 0, name='glass'); box(x0 + .55, yb, z0 + .25, x1 - .55, yt, z0 + .35, 'glasslit', 0, name='glass')
    box(x0 + .25, yb, z0 + .55, x0 + .35, yt, z1 - .55, 'glasslit', 0, name='glass'); box(x1 - .35, yb, z0 + .55, x1 - .25, yt, z1 - .55, 'glasslit', 0, name='glass')
    for y in (yb + (yt - yb) * .33, yb + (yt - yb) * .66):       # muntin bars on the glass
        for a in ((x0 + .5, x1 - .5, z1 - .25, z1 - .1), (x0 + .5, x1 - .5, z0 + .1, z0 + .25)): box(a[0], y - .15, a[2], a[1], y + .15, a[3], m, 0, name='bar')
    bevel_box(x0 - .5, yt, z0 - .5, x1 + .5, yt + .7, z1 + .5, m, .1, 'top band')
    cz = (z0 + z1) / 2
    loft([[(x0 - .5, yt + .7, z0 - .5), (x1 + .5, yt + .7, z0 - .5), (x1 + .5, yt + .7, z1 + .5), (x0 - .5, yt + .7, z1 + .5)], [(-1.2, h / 2 - 1.4, cz - 1.2), (1.2, h / 2 - 1.4, cz - 1.2), (1.2, h / 2 - 1.4, cz + 1.2), (-1.2, h / 2 - 1.4, cz + 1.2)]], m, 'roof')
    lathe([(.8, 0), (.8, .3), (.4, .5), (.5, .9), (0, 1.4)], (0, h / 2 - 1.4, cz), m, 12, 'y', 'finial')
    for k in range(3):       # three candle lamps
        a = k * 2 * math.pi / 3; x, z = 1.4 * math.cos(a), cz + 1.4 * math.sin(a)
        cyl((x, yb, z), (x, yb + 3.2, z), .45, 'numplate', 10, name='candle sleeve'); lathe([(0, 0), (.4, .3), (.45, .9), (0, 1.8)], (x, yb + 3.2, z), 'bulb', 10, 'y', 'flame bulb')


def vanity_C():
    W = 32.0; mb, bn = 'mblack', 'bnickel'
    bevel_box(-W / 2, -.75, 0, W / 2, .75, 1.1, mb, .2, 'bar')
    bevel_box(-2.2, -1.3, 0, 2.2, 1.3, .5, mb, .2, 'mounting plate')
    for k in range(4):
        x = -W / 2 + W * (k + .5) / 4
        tube(curve([(x, 0, .9), (x, 0, 2.6), (x, -.6, 3.9)], 4), .28, bn, 10, 'arm')
        lathe([(.0, 0), (.75, 0), (.8, -.3), (.6, -.9)], (x, -.5, 4.0), bn, 16, 'y', 'cup')
        cyl((x, -1.4, 4.0), (x, -.9, 4.0), .55, mb, 14, name='socket')
        for yy in (-1.3, -5.5):      # clear glass cylinder: only its rims catch the light
            t = np.linspace(0, 2 * math.pi, 25); tube(np.stack([x + 1.2 * np.cos(t), np.full(25, yy), 4.0 + 1.2 * np.sin(t)], 1), .09, 'clear', 6, 'glass rim')
        lathe([(0, -1.4), (.65, -1.9), (.8, -3.2), (.5, -4.2), (0, -4.4)], (x, 0, 4.0), 'bulb', 14, 'y', 'bulb')


def disk_L():
    lathe([(0, 0), (3.6, 0), (3.75, -.15), (3.75, -.55), (3.5, -.75), (3.2, -.8), (0, -.8)], (0, 0, 0), 'mwhite', 40, 'y', 'housing')
    lathe([(0, -.79), (3.1, -.79), (3.0, -.95), (0, -.98)], (0, 0, 0), 'diffuser', 40, 'y', 'lens')


def pendant_P(L):
    """L: overall length, ceiling to the bottom of the shade (inches)."""
    bn = 'bnickel'; R = 3.9; Hs = 7.0
    lathe([(0, 0), (2.5, 0), (2.5, -.35), (2.2, -.9), (.4, -1.1), (0, -1.1)], (0, 0, 0), bn, 28, 'y', 'canopy')
    cyl((0, -L + Hs + .6, 0), (0, -1.0, 0), .25, bn, 10, name='stem')
    lathe([(.0, -L + Hs + .9), (.7, -L + Hs + .9), (.75, -L + Hs - .2), (.55, -L + Hs - .4)], (0, 0, 0), bn, 16, 'y', 'cap')
    prof = [(.6, -L + Hs - .3), (1.6, -L + Hs - .5), (2.6, -L + Hs - 1.6), (3.3, -L + 2.6), (3.7, -L + 1.0), (R, -L)]
    lathe(prof, (0, 0, 0), 'mwhite', 36, 'y', 'shade', cap0=False, cap1=False)
    lathe([(p[0] - .06, p[1] + .02) for p in prof], (0, 0, 0), 'mwhite', 36, 'y', 'shade inside', cap0=False, cap1=False)
    lathe([(0, -L + Hs - 1.2), (.9, -L + Hs - 1.6), (1.3, -L + 2.6), (.9, -L + 1.6), (0, -L + 1.3)], (0, 0, 0), 'bulb', 16, 'y', 'bulb')


def track_T():
    W = 29.0; bn = 'bnickel'
    lathe([(0, 0), (2.4, 0), (2.4, -.3), (2.1, -.6), (0, -.6)], (0, 0, 0), bn, 24, 'y', 'canopy')
    bevel_box(-W / 2, -1.5, -.5, W / 2, -.6, .5, bn, .12, 'track')
    for k in range(4):
        x = -W / 2 + W * (k + .5) / 4; t = math.radians(25) * (1 if k % 2 else -1)
        bevel_box(x - .35, -2.1, -.25, x + .35, -1.5, .25, bn, .06, 'adapter')
        c = np.array([x, -3.4, 0]); a = np.array([0, -math.cos(t), math.sin(t)])
        cyl(c - a * 2.0, c + a * 2.0, 1.15, bn, 20, name='head')
        cyl(c + a * 2.0, c + a * 2.05, 1.0, 'bulb', 18, name='lamp face')
        tube([c - a * .5 + [0, 1.3, 0], c + [0, 1.6, 0]], .12, bn, 6, 'yoke')


def wallpack_WP():
    W, H, D = 11.8, 9.25, 5.1; m = 'bronze'
    loft([[(-W / 2, -H / 2, 0), (W / 2, -H / 2, 0), (W / 2, H / 2, 0), (-W / 2, H / 2, 0)],
          [(-W / 2 + .8, -H / 2 + .4, D), (W / 2 - .8, -H / 2 + .4, D), (W / 2 - .8, H / 2 - 1.8, D - .6), (-W / 2 + .8, H / 2 - 1.8, D - .6)]], m, 'housing', bevel=.15)
    loft([[(-W / 2 + 1.4, -H / 2 + .05, .6), (W / 2 - 1.4, -H / 2 + .05, .6), (W / 2 - 1.6, -H / 2 + .45, D - .3), (-W / 2 + 1.6, -H / 2 + .45, D - .3)],
          [(-W / 2 + 1.5, -H / 2 - .1, .8), (W / 2 - 1.5, -H / 2 - .1, .8), (W / 2 - 1.7, -H / 2 + .3, D - .4), (-W / 2 + 1.7, -H / 2 + .3, D - .4)]], 'diffuser', 'lens')
    bevel_box(-1.2, -H / 2 + .8, D - .05, 1.2, -H / 2 + 1.6, D + .05, 'grey', .05, 'badge')


def wallpack_WP1():
    W, H, D = 11.8, 9.25, 5.1; m = 'bronze'
    prism_yz([(-H / 2, 0), (-H / 2, D), (-H / 2 + 1.3, D), (H / 2, 1.0), (H / 2, 0)], -W / 2, W / 2, m, 'housing', bevel=.2)
    box(-W / 2 + .8, -H / 2 - .06, .7, W / 2 - .8, -H / 2 + .02, D - .7, 'diffuser', 0, name='lens')
    box(-W / 2 + .4, -H / 2 + .4, D - .02, W / 2 - .4, -H / 2 + .9, D + .03, 'darkgrey', 0, name='reveal')


def emergency_X():
    W, H, D = 12.6, 7.1, 3.7; m = 'mwhite'
    bevel_box(-W / 2, -H / 2, 0, W / 2, H / 2 - 1.4, D, m, .35, 'housing')
    for k in range(10): box(-2.6 + k * .55, H / 2 - 2.4, D - .02, -2.35 + k * .55, H / 2 - 1.9, D + .02, 'darkgrey', 0, name='vent slot')
    bevel_box(-.5, -H / 2 + 1.0, D, .5, -H / 2 + 1.5, D + .2, 'red', .05, 'test button'); cyl((1.2, -H / 2 + 1.25, D), (1.2, -H / 2 + 1.25, D + .15), .15, 'led', 8, name='charge light')
    for s in (-1, 1):
        x = s * 3.6; c = np.array([x, H / 2 - .2, D * .55]); a = np.array([s * .35, -.25, .9]); a /= np.linalg.norm(a)
        lathe([(0, 0), (.8, 0), (.8, .5), (0, .6)], (x, H / 2 - 1.45, D * .55), m, 12, 'y', 'swivel')
        cyl(c - a * 1.0, c + a * 1.6, 1.5, m, 22, name='lamp head'); cyl(c + a * 1.6, c + a * 1.68, 1.25, 'diffuser', 20, name='lamp lens')


def fan_H(drop):
    """drop: ceiling to the blade plane (inches); 52 in. sweep, 5 blades, white."""
    m = 'mwhite'
    lathe([(0, 0), (2.9, 0), (2.9, -.4), (2.3, -2.6), (.6, -3.0), (0, -3.0)], (0, 0, 0), m, 28, 'y', 'canopy')
    yb = -drop; hm = 4.2
    if drop > 9: cyl((0, yb + hm + .5, 0), (0, -2.6, 0), .45, m, 12, name='down rod')
    lathe([(.8, yb + hm + 1.2), (2.6, yb + hm + .8), (3.9, yb + hm), (4.1, yb + 1.0), (3.6, yb), (2.0, yb - .9), (0, yb - 1.1)], (0, 0, 0), m, 32, 'y', 'motor housing')
    lathe([(0, yb - 1.1), (2.0, yb - .9)], (0, 0, 0), 'grey', 32, 'y', 'switch cup', cap0=False, cap1=False)
    tube([(.6, yb - 1.1, 0), (.6, yb - 3.0, 0)], .03, 'satin', 4, 'pull chain')
    for k in range(5):
        a = 2 * math.pi * k / 5 + .3; d = np.array([math.cos(a), 0, math.sin(a)]); e = np.array([-math.sin(a), 0, math.cos(a)])
        c = np.array([0, yb + .4, 0])
        loft([[tuple(c + d * 3.9 - e * .5 + [0, .3, 0]), tuple(c + d * 3.9 + e * .5 + [0, .3, 0]), tuple(c + d * 3.9 + e * .5), tuple(c + d * 3.9 - e * .5)],
              [tuple(c + d * 8.0 - e * 1.6 + [0, .15, 0]), tuple(c + d * 8.0 + e * 1.6 + [0, .15, 0]), tuple(c + d * 8.0 + e * 1.6 - [0, .15, 0]), tuple(c + d * 8.0 - e * 1.6 - [0, .15, 0])]], 'satin', 'blade iron')
        r = [(8.0, 2.3), (14, 2.6), (20, 2.75), (26, 2.6)]
        rings = [[tuple(c + d * q - e * wd + [0, .25, 0]), tuple(c + d * q + e * wd + [0, .25, 0]), tuple(c + d * q + e * wd + [0, -.05, 0]), tuple(c + d * q - e * wd + [0, -.05, 0])] for q, wd in r]
        loft(rings, m, 'blade', bevel=.05)


TYPES = dict(A=lantern_A, Q=lantern_Q, C=vanity_C, T=track_T, WP=wallpack_WP, WP1=wallpack_WP1, X=emergency_X)
NOTE = dict(A='Canarm outdoor lantern 6-1/2 x 9-1/4 x 7-3/4, black (E5.1 type A)', Q='Melissa Lighting U8176 wall lantern, black (E5.1 type Q)',
            C='Canarm Cedar IVL762A04BKN 4-light vanity, 32 in. (E5.1 type C)', T='Canarm Hudson IT517A04BN 4-light track, 29 in. (E5.1 type T)',
            WP='Westgate LWA-50 wall pack, bronze (E5.1 type WP)', WP1='ILP VWS2 wall pack (E5.1 type WP1)', X='Sure-Lites SEL50 emergency light (E5.1 type X)')


def run(want):
    seen = {}; tris = 0
    for e in elements():
        f = e.get('fixture', '')
        if f in seen or not f.startswith('hf-') or e['category'] not in ('electrical_devices', 'electrical_trim'): continue
        typ = (e.get('light') or {}).get('type') or ('H' if e['category'] == 'electrical_trim' and e['size'][0] > 1 else None)
        if typ is None or (want and typ not in want): continue
        seen[f] = typ; reset(); s = e['size']
        if typ in TYPES:
            TYPES[typ](); tris += wall_fit(f, s, e['light']['dir'], NOTE[typ], f'light_{typ}') if typ != 'T' else 0
            if typ == 'T': tris += ceiling_fit(f, s, NOTE[typ], 'light_T')
        elif typ == 'P':
            pendant_P(s[1] / IN); tris += ceiling_fit(f, s, 'Canarm Joni IPL759A01BN pendant, matte white (E5.1 type P)', 'light_P')
        elif typ == 'H':
            fan_H(s[1] / IN - .6); tris += ceiling_fit(f, s, 'Kichler 330016WH Basics Pro Premier 52 in. fan, white (E5.1 type H)', 'ceiling_fan')
    if not want or 'L' in want:
        reset(); disk_L()
        lo, hi = bounds(); shift(0, -lo[1], 0); tris += save('can_light', .19 / IN, .026 / IN, .19 / IN, G, 'Canarm 6 in. LED disk (E5.1 type L)')
    print('LIGHTS', len(seen) + 1, 'models,', tris, 'triangles')


if __name__ == '__main__':
    run(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
