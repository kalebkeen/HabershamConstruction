"""Downspouts, the fire department connections, fire hydrants and the pad-mounted transformers.
(gutter() is kept but not used: the architect's half-round gutters stay, as the plans name no profile.)

These were the architect's plain shapes (hf-*). Each gets a version 2 model under the same name, so the
records keep their place and turn; only the drawn shape changes. The side that faces away from the building
is worked out from the records (every record of a name agrees), so gutter fronts and downspout offsets face
out. Colors follow the old models (white aluminum gutters and downspouts, red hydrant, green transformer).
- Gutters: 6 in. K-style, seamless aluminum, hidden hangers every 24 in., end caps.
- Downspouts: 2 x 3 in. rectangular, offset to the gutter outlet with two elbows at the top, straps every
  10 ft, and a kick-out elbow at the bottom.
- FDC: wall-mounted 2 1/2 x 2 1/2 in. Siamese connection, brass inlets with caps and chains, chrome plate.
- Hydrant: dry-barrel fire hydrant, two 2 1/2 in. hose nozzles and a 4 1/2 in. pumper nozzle, caps on
  chains; the black part below is the buried barrel, the breakaway flange at grade.
- Transformer: pad-mounted, green cabinet with two front doors, hinges, lock hasp and warning labels, on its pad.
blender -b -P site_parts.py
"""
import sys, os, json, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *
import bpy
from mathutils import Matrix

G = 'Site'
M.update(gutter=((.90, .90, .89), .40, .25, 0), gutter_in=((.80, .80, .79), .50, .25, 0), strap=((.86, .86, .85), .45, .3, 0),
         hyd_red=((.78, .12, .10), .40, 0, 0), hyd_dark=((.22, .23, .25), .60, .2, 0), brass=((.72, .58, .30), .30, .8, 0),
         chrome_p=((.82, .83, .84), .15, .8, 0), chain=((.55, .55, .55), .40, .8, 0), tx_green=((.25, .36, .27), .50, .1, 0),
         tx_dark=((.16, .23, .18), .60, .1, 0), pad=((.72, .71, .68), .90, 0, 0), warn=((.95, .78, .10), .50, 0, 0), warn_k=((.05, .05, .05), .5, 0, 0))


def turn(deg):
    """Turns everything made so far about the vertical (model y) axis."""
    R = Matrix.Rotation(math.radians(deg), 4, 'Z')      # lib stores model (x, y, z) as Blender (x, -z, y): model up is Blender z
    for o in bpy.context.scene.objects:
        if o.type == 'MESH': o.data.transform(R)


def seg_yz(p0, p1, x0, x1, t, m, name):
    """A straight piece of rectangular section between two (y, z) points, t thick, x0..x1 wide."""
    (y0, z0), (y1, z1) = p0, p1
    dy, dz = y1 - y0, z1 - z0; L = math.hypot(dy, dz) or 1.0
    ny, nz = -dz / L * t / 2, dy / L * t / 2
    prism_yz([(y0 + ny, z0 + nz), (y1 + ny, z1 + nz), (y1 - ny, z1 - nz), (y0 - ny, z0 - nz)], x0, x1, m, name)


# ---- gutters: length along x, back (fascia) at -z, front at +z; inches
def gutter(L, H, D):
    b, f = -D / 2, D / 2; t = .04
    pts = [(0, b + .3), (0, f - 1.4), (.9, f - .5), (H * .45, f - .2), (H * .55, f - .55), (H, f)]      # K face, bottom to top lip
    box(-L / 2, 0, b, L / 2, H * .92, b + t, 'gutter_in', 0, name='back')
    for k in range(len(pts) - 1): seg_yz(pts[k], pts[k + 1], -L / 2, L / 2, t * 1.5, 'gutter', 'K face')
    box(-L / 2, H - .18, f - .35, L / 2, H + .02, f + .02, 'gutter', 0, name='top lip')
    for x in np.arange(-L / 2 + 12, L / 2 - 4, 24.0):
        box(x - .5, H * .80, b, x + .5, H * .86, f - .35, 'strap', 0, name='hidden hanger')
    for x in (-L / 2, L / 2 - .06):
        prism_yz([(0, b), (0, f - 1.4), (.9, f - .5), (H * .45, f - .2), (H * .55, f - .55), (H, f), (H, b)], x, x + .06, 'gutter', 'end cap')


# ---- downspouts: offset along +z (away from the wall), wall at -z; x across the pipe; inches
def downspout(H, D):
    w0 = -D / 2; P = 2.0      # pipe 2 in. out from the wall face, 3 in. along it
    zc = w0 + P / 2; zo = D / 2 - 1.5                                    # on the wall; under the gutter outlet
    top, kick = H - 16.0, 12.0
    seg_yz((kick, zc), (top - (zo - zc), zc), -1.5, 1.5, P, 'gutter', 'downspout')
    seg_yz((top - (zo - zc), zc), (top, zo), -1.5, 1.5, P, 'gutter', 'offset')
    seg_yz((top, zo), (H, zo), -1.5, 1.5, P, 'gutter', 'outlet')
    seg_yz((kick, zc), (1.0, zc + 9.0), -1.5, 1.5, P, 'gutter', 'kick-out elbow')
    for y in np.arange(kick + 24, top - (zo - zc) - 6, 120.0):
        box(-1.7, y, w0 - .05, 1.7, y + 1.2, w0 + P + .15, 'strap', 0, name='strap')


def fdc(W, H, D):
    """Wall-mounted Siamese FDC: chrome plate on the wall (-z), brass inlets with caps toward +z."""
    b = -D / 2; yc = H / 2
    cyl((0, yc, b), (0, yc, b + .35), W / 2 * .95, 'chrome_p', 32, name='escutcheon plate')
    cyl((0, yc, b + .35), (0, yc, b + 2.0), 2.2, 'brass', 20, name='body')
    for s in (-1, 1):
        x = s * 2.3
        cyl((x * .4, yc, b + 1.5), (x, yc - .6, b + 3.8), 1.35, 'brass', 18, name='inlet neck')
        cyl((x, yc - .6, b + 3.8), (x, yc - .6, b + 5.0), 1.6, 'brass', 6, name='cap (hex lugs)')
        cyl((x, yc - .6, b + 5.0), (x, yc - .6, b + 5.4), 1.1, 'brass', 18, name='cap face')
        tube([(x * .4, yc - 1.8, b + 1.0), (x * .9, yc - 3.2, b + 2.5), (x, yc - 2.0, b + 4.2)], .08, 'chain', 5, 'chain')


def hydrant(W, H, D, grade):
    """Dry-barrel hydrant; y = grade is the ground line (the breakaway flange)."""
    cyl((0, 0, 0), (0, grade, 0), 3.3, 'hyd_dark', 20, name='buried barrel')
    cyl((0, grade - .6, 0), (0, grade + 1.0, 0), 5.2, 'hyd_red', 24, name='breakaway flange')
    for a in range(8):
        cyl((4.5 * math.cos(a * math.pi / 4), grade + .9, 4.5 * math.sin(a * math.pi / 4)), (4.5 * math.cos(a * math.pi / 4), grade + 1.6, 4.5 * math.sin(a * math.pi / 4)), .35, 'hyd_dark', 6, name='flange bolt')
    top = H - 4.5
    cyl((0, grade + 1.0, 0), (0, top - 4.0, 0), 4.2, 'hyd_red', 24, name='barrel')
    lathe([(4.6, 0), (4.6, .8), (4.2, 2.0), (3.0, 3.6), (1.4, 4.0)], (0, top - 4.0, 0), 'hyd_red', 24, 'y', 'bonnet')
    cyl((0, top, 0), (0, top + 1.6, 0), 1.0, 'hyd_dark', 5, name='operating nut')
    yn = grade + (top - grade) * .55
    for s in (-1, 1):
        cyl((s * 3.8, yn, 0), (s * 6.6, yn, 0), 1.55, 'hyd_red', 16, name='hose nozzle')
        cyl((s * 6.6, yn, 0), (s * 7.8, yn, 0), 1.8, 'hyd_red', 6, name='nozzle cap')
    cyl((0, yn + .5, 3.8), (0, yn + .5, D / 2 - 1.2), 2.6, 'hyd_red', 18, name='pumper nozzle')
    cyl((0, yn + .5, D / 2 - 1.2), (0, yn + .5, D / 2), 2.9, 'hyd_red', 6, name='pumper cap')
    for s in (-1, 1): tube([(s * 3.9, yn + 2.5, 1.0), (s * 6.0, yn + 1.0, .8), (s * 7.2, yn + .2, .5)], .09, 'chain', 5, 'chain')


def transformer(W, H, D, pad_h, cab_w, cab_d):
    """Pad-mounted transformer; doors on the front (+z)."""
    bevel_box(-W / 2, 0, -D / 2, W / 2, pad_h, D / 2, 'pad', .6, 'concrete pad')
    x0, x1, z0, z1 = -cab_w / 2, cab_w / 2, -cab_d / 2, cab_d / 2
    bevel_box(x0, pad_h, z0, x1, H - 2.0, z1, 'tx_green', .6, 'cabinet')
    prism_yz([(H - 2.0, z0 - .5), (H - 2.0, z1 + .5), (H - .6, z1 - 2.0), (H - .6, z0 + 2.0)], x0 - .5, x1 + .5, 'tx_green', 'sloped top')
    box(-.15, pad_h + 2, z1, .15, H - 3.0, z1 + .2, 'tx_dark', 0, name='door seam')
    for s in (-1, 1):
        for y in (pad_h + 8, H - 10): box(s * (cab_w / 2 - 1.2) - .6, y, z1, s * (cab_w / 2 - 1.2) + .6, y + 4, z1 + .6, 'tx_dark', 0, name='hinge')
    bevel_box(1.0, H * .55, z1, 4.5, H * .55 + 2.0, z1 + 1.0, 'tx_dark', .2, 'lock hasp')
    cyl((-2.5, H * .55 + 1.0, z1), (-2.5, H * .55 + 1.0, z1 + .9), .9, 'tx_dark', 5, name='penta-head bolt')
    for s in (-1, 1):
        box(s * cab_w / 4 - 4, H * .70, z1, s * cab_w / 4 + 4, H * .70 + 5, z1 + .05, 'warn', 0, name='warning label')
        box(s * cab_w / 4 - 3, H * .70 + 3.6, z1 + .05, s * cab_w / 4 + 3, H * .70 + 4.3, z1 + .07, 'warn_k', 0, name='label text')


def sides(E):
    """For each gutter and downspout model: its outward axis ('x' or 'z', the record's local axis) and sign,
    away from the middle of its building. Every record of a name agrees (checked 2026-12-17)."""
    bc = {}
    for e in E:
        if e['category'] in ('drywall', 'roofing', 'siding', 'struct_slab'): bc.setdefault(e['building'], []).append(e['center'])
    bc = {b: np.mean(v, 0) for b, v in bc.items()}
    out = {}
    for f in {e['fixture'] for e in E if e['category'] in ('gutters', 'downspouts') and e.get('fixture')}:
        R = [e for e in E if e.get('fixture') == f]; s = R[0]['size']
        if R[0]['category'] == 'gutters': short = 2 if s[0] > s[2] else 0
        else: short = 0 if s[0] > s[2] else 2
        v = []
        for e in R:
            a = math.radians(e['rot_y']); ax = np.array([math.cos(a), 0, -math.sin(a)]) if short == 0 else np.array([math.sin(a), 0, math.cos(a)])
            d = np.array(e['center']) - bc[e['building']]; d[1] = 0
            v.append(float(d @ ax))
        out[f] = dict(cat=R[0]['category'], axis='x' if short == 0 else 'z', out=1 if np.mean(v) > 0 else -1)
    return out


def run():
    E = elements(); t = 0
    info = sides(E)
    sizes = {}
    for e in E:
        f = e.get('fixture') or ''
        if e['category'] in ('downspouts', 'hydrants', 'transformers') and f.startswith('hf-'): sizes.setdefault(f, (e['category'], [v / IN for v in e['size']]))
    for nm, (cat, (W, H, D)) in sorted(sizes.items()):
        reset()
        if cat == 'gutters':
            o = info[nm]; along_x = o['axis'] == 'z'      # the short (outward) axis is z when the gutter runs along x
            L = W if along_x else D; Dg = D if along_x else W
            gutter(L, H, Dg)
            turn((0 if o['out'] > 0 else 180) if along_x else (90 if o['out'] > 0 else -90))
            note = '6 in. K-style seamless aluminum gutter, hidden hangers 24 in. o.c.'
        elif cat == 'downspouts':
            o = info[nm]; Dd = W if o['axis'] == 'x' else D
            downspout(H, Dd)
            turn((0 if o['out'] > 0 else 180) if o['axis'] == 'z' else (90 if o['out'] > 0 else -90))
            note = '2 x 3 in. aluminum downspout, offset to the gutter, kick-out at the bottom'
        elif nm == 'hf-c951a44f439d':
            fdc(W, H, D); note = 'Wall-mounted 2 1/2 x 2 1/2 in. Siamese fire department connection'
        elif cat == 'hydrants':
            hydrant(W, H, D, H * .55); note = 'Dry-barrel fire hydrant: two 2 1/2 in. hose nozzles, 4 1/2 in. pumper nozzle'
        elif cat == 'transformers':
            transformer(W, H, D, H * .13, W * .77, D * .72); note = 'Pad-mounted transformer on its concrete pad'
        else: continue
        t += save(nm, W, H, D, G, note + '. Replaces the plain shape; same place and size.', blend_name=cat)
    print('SITE PARTS', t, 'triangles')


if __name__ == '__main__':
    run()
