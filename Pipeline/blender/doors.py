"""Doors, door frames and door hardware in fine detail (names come from Pipeline/door_hardware.py).

Interior doors: Masonite Select Series Riverside Smooth, 5 equal flat panels, hollow core 1-3/8 in. (door schedule
A5.5 d3/d4/d7/d8/d11/d12), SW 7008 Alabaster. Three 3-1/2 in. hinges. First floor: lever sets, Better Home Products
Waterfront lever; second and third floors: knob sets, Better Home Products Noe Valley knob (notes 4.1, 4.2), satin
nickel, 36 in. to the center.
Unit entry doors: steel, 2 raised panels, 1-3/4 in. (ThermaTru, A5.5 d1/d5/d9), the building's door color outside
(finish schedule, G1.1) and Alabaster inside. dormakaba Saffire LX-D smart deadbolt with its key-fob reader outside
(note 1.1), lever (first floor) or knob (upper floors) in satin nickel, door viewer at 60 in. (note 1.5),
self-closing hinges (note 1.4).
Door frames: 3/4 in. jambs with a stop; interior casing 1x4 at the sides and 1x6 at the head (interior finish
schedule), Alabaster. Entry frames have the breezeway trim outside instead: 5/4x4 jamb trim, 5/4x6 head and a 5/4x4
cap at 10 degrees (details C3/D3, A5.5), SW Charleston White.
Models are made at each record's own size. blender -b -P doors.py [-- name ...]
"""
import sys, os, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *
sys.path.insert(0, os.path.join(lib.P, 'Pipeline'))
from finish_colors import DOORS, ALABASTER, CHARLESTON_WHITE

G = 'Doors'
color('alabaster', hexrgb(ALABASTER), .42)


def knob(x, y, zf, sg):
    """Noe Valley style round knob and rose; sg: which face (+1 / -1)."""
    lathe([(1.25, 0), (1.25, .12 * sg), (1.05, .28 * sg), (.42, .4 * sg), (.36, 1.2 * sg), (.55, 1.45 * sg), (1.05, 1.85 * sg), (1.12, 2.15 * sg), (.95, 2.5 * sg), (.4, 2.62 * sg), (0, 2.63 * sg)], (x, y, zf), 'satin', 28, 'z', 'knob')


def lever(x, y, zf, sg, toward):
    """Waterfront style straight lever; toward: -1 points to the hinge side."""
    lathe([(1.25, 0), (1.25, .12 * sg), (1.05, .28 * sg), (.42, .4 * sg), (.4, 1.0 * sg)], (x, y, zf), 'satin', 24, 'z', 'rose')
    cyl((x, y, zf + 1.0 * sg), (x, y, zf + 2.1 * sg), .45, 'satin', 16, name='lever hub')
    pts = [(x, y, zf + 1.9 * sg), (x + toward * 1.2, y, zf + 2.15 * sg), (x + toward * 4.4, y - .05, zf + 2.15 * sg), (x + toward * 4.6, y - .1, zf + 1.9 * sg)]
    tube(curve(pts, 4), [.34, .3, .28, .28, .28, .28, .28, .28, .28, .28, .3, .32, .32][:len(curve(pts, 4))], 'satin', 12, 'lever')


def hinges(x, H, z0, z1, ys):
    for y in ys:
        box(x - .06, y - 1.75, z0 + .15, x + .06, y + 1.75, z1 - .15, 'satin', 0, name='hinge leaf')
        cyl((x, y - 1.75, z0 + .1), (x, y + 1.75, z0 + .1), .28, 'satin', 12, name='hinge barrel')
        for k in (-1.75, 1.75): lathe([(.3, 0), (.15, .2 * (1 if k > 0 else -1))], (x, y + k, z0 + .1), 'satin', 10, 'y', 'hinge tip')


def flat_panel(x0, x1, y0, y1, z, sg, m):
    """A recessed flat panel with a square-cut (shaker) edge on the face at z (sg: outward)."""
    d = .22
    box(x0, y0, z - sg * d, x1, y1, z - sg * (d + .02), m, 0, name='panel')
    for a in ((x0, y0, x0 + .1, y1), (x1 - .1, y0, x1, y1), (x0 + .1, y0, x1 - .1, y0 + .1), (x0 + .1, y1 - .1, x1 - .1, y1)):
        box(a[0], a[1], z - sg * d, a[2], a[3], z, m, 0, name='panel edge')


def interior_door(name, W, H, hw, size):
    reset(); T = 1.375; z0, z1 = -T / 2, T / 2; m = 'alabaster'
    x0, x1, y0, y1 = -W / 2, W / 2, -H / 2, H / 2
    st, tr, br, mr = 4.6, 4.6, 7.4, 3.6
    n = 5; ph = (H - tr - br - mr * (n - 1)) / n
    # the faces are skins over a frame: draw the face frame as stiles and rails, and the five recesses
    for a, b in ((x0, x0 + st), (x1 - st, x1)): bevel_box(a, y0, z0, b, y1, z1, m, .06, 'stile')
    ys = [y0 + br + k * (ph + mr) for k in range(n)]
    bevel_box(x0 + st, y0, z0, x1 - st, y0 + br, z1, m, .06, 'bottom rail'); bevel_box(x0 + st, y1 - tr, z0, x1 - st, y1, z1, m, .06, 'top rail')
    for k in range(1, n): bevel_box(x0 + st, ys[k] - mr, z0, x1 - st, ys[k], z1, m, .06, 'mid rail')
    for k in range(n):
        for sg, zf in ((1, z1), (-1, z0)): flat_panel(x0 + st, x1 - st, ys[k], ys[k] + ph, zf, sg, m)
        box(x0 + st, ys[k], z0 + .24, x1 - st, ys[k] + ph, z1 - .24, m, 0, name='core')
    hinges(x0, H, z0, z1, (y1 - 7 - 1.75, y0 + 11 + 1.75, (y1 - 7 + y0 + 11) / 2))
    hy = y0 + 35.5; hx = x1 - 2.375
    for sg, zf in ((1, z1), (-1, z0)): knob(hx, hy, zf, sg) if hw == 'k' else lever(hx, hy, zf, sg, -1)
    box(x1 - .02, hy - 1.1, -.5, x1 + .02, hy + 1.1, .5, 'satin', 0, name='latch plate')
    return save_fit(name, size, 'z', 1, G, 'Masonite Select Series Riverside Smooth 5-panel, ' + ('lever' if hw == 'l' else 'knob') + ' set; A5.5', blend_name='interior_door_' + ('lever' if hw == 'l' else 'knob'))


def raised_panel(x0, x1, y0, y1, zf, sg, m):
    """A raised panel pressed into the steel skin: cove down, flat field up."""
    e = 1.6; d = .3
    loft([[(x0, y0, zf), (x1, y0, zf), (x1, y1, zf), (x0, y1, zf)],
          [(x0 + .35, y0 + .35, zf - sg * d), (x1 - .35, y0 + .35, zf - sg * d), (x1 - .35, y1 - .35, zf - sg * d), (x0 + .35, y1 - .35, zf - sg * d)],
          [(x0 + e, y0 + e, zf - sg * .12), (x1 - e, y0 + e, zf - sg * .12), (x1 - e, y1 - e, zf - sg * .12), (x0 + e, y1 - e, zf - sg * .12)]], m, 'raised panel', cap0=False, cap1=True, smooth=25)


def entry_door(name, W, H, hw, b, face, size):
    reset(); T = 1.75; z0, z1 = -T / 2, T / 2; ext = 1 if face == 'a' else -1
    out = color('door_b' + b, hexrgb(DOORS[b]), .38); m_in = 'alabaster'
    x0, x1, y0, y1 = -W / 2, W / 2, -H / 2, H / 2
    st, tr, br = 4.9, 4.9, 9.0
    lock_y0, lock_y1 = y0 + 30, y0 + 39        # lock rail behind the lockset
    for zf, sg, m in ((ext * T / 2, ext, out), (-ext * T / 2, -ext, m_in)):
        zb = zf - sg * .06
        a, c = (zb, zf) if sg > 0 else (zf, zb)
        for p_ in ((x0, y0, x0 + st, y1), (x1 - st, y0, x1, y1), (x0 + st, y1 - tr, x1 - st, y1), (x0 + st, lock_y0, x1 - st, lock_y1), (x0 + st, y0, x1 - st, y0 + br)):
            box(p_[0], p_[1], a, p_[2], p_[3], c, m, 0, name='skin')
        raised_panel(x0 + st, x1 - st, lock_y1, y1 - tr, zf, sg, m)
        raised_panel(x0 + st, x1 - st, y0 + br, lock_y0, zf, sg, m)
    box(x0 + .06, y0, -.4, x1 - .06, y1 - .06, .4, 'steel_d', 0, name='core')
    for a, c in ((x0, x0 + .06), (x1 - .06, x1)): box(a, y0, z0 + .06, c, y1, z1 - .06, out, 0, name='edge')
    box(x0, y1 - .06, z0 + .06, x1, y1, z1 - .06, out, 0, name='top edge')
    box(x0 + .2, y0 - .05, z0 + .1, x1 - .2, y0 + .6, z1 - .1, 'rubber', 0, name='door bottom sweep')
    hinges(x0, H, z0, z1, (y1 - 7 - 2, y0 + 11 + 2, (y1 - 7 + y0 + 11) / 2))
    hx = x1 - 2.375; hy = y0 + 35.5; dy = y0 + 41.0
    for sg in (ext, -ext):
        zf = sg * T / 2
        knob(hx, hy, zf, sg) if hw == 'k' else lever(hx, hy, zf, sg, -1)
    # Saffire LX-D: reader escutcheon outside (satin nickel with a black reader face), thumb turn housing inside
    zo = ext * T / 2
    a, c = sorted((zo, zo + ext * .55)); bevel_box(hx - 1.35, dy - 3.1, a, hx + 1.35, dy + 3.1, c, 'satin', .25, 'deadbolt reader housing')
    a, c = sorted((zo + ext * .55, zo + ext * .6)); bevel_box(hx - 1.0, dy - 1.2, a, hx + 1.0, dy + 2.6, c, 'gloss', .15, 'card reader face')
    lathe([(.45, 0), (.45, .06 * ext), (0, .08 * ext)], (hx, dy - 2.0, zo + ext * .55), 'keyhole', 16, 'z', 'key cylinder')
    zi = -ext * T / 2
    a, c = sorted((zi, zi - ext * .9)); bevel_box(hx - 1.4, dy - 3.4, a, hx + 1.4, dy + 3.0, c, 'satin', .35, 'deadbolt inside housing')
    a, c = sorted((zi - ext * .9, zi - ext * 1.6)); box(hx - .25, dy - 1.0, a, hx + .25, dy + .4, c, 'satin', .08, name='thumb turn')
    # door viewer, 60 in. up
    for sg in (1, -1):
        zf = sg * T / 2; lathe([(.55, 0), (.55, .08 * sg), (.42, .16 * sg), (.25, .18 * sg), (0, .18 * sg)], (0, y0 + 59.5, zf), 'satin', 18, 'z', 'door viewer')
    box(x1 - .02, hy - 1.1, -.6, x1 + .02, dy + 1.1, .6, 'satin', 0, name='latch and bolt plates')
    return save_fit(name, size, 'z', 1, G, f'Unit entry door, steel 2 raised panels, building {b} color outside; Saffire LX-D deadbolt; A5.5 notes 1.1-1.5', blend_name=f'entry_door_bldg{b}')


def riser_door(name, W, H, size):
    """Sprinkler riser room door (A5.5 d0, elevation 1/A4.0): steel, 2 raised panels, 1 hr, white, lever and deadbolt, its sign on
    the breezeway side. The leaf alone: hinge at -x, outside at -z; its frame is a door_frame model with the breezeway trim."""
    reset(); T = 1.75; z0, z1 = -T / 2, T / 2; m = color('riser_white', (.93, .93, .92), .38); red = color('riser_sign', (.62, .08, .07), .5); pale = color('riser_sign_text', (.95, .95, .94), .5)
    x0, x1, y0, y1 = -W / 2, W / 2, -H / 2, H / 2; st, tr, br = 4.9, 4.9, 9.0; l0, l1 = y0 + 30, y0 + 39
    for sg in (1, -1):
        zf = sg * T / 2; a, c = sorted((zf - sg * .06, zf))
        for p_ in ((x0, y0, x0 + st, y1), (x1 - st, y0, x1, y1), (x0 + st, y1 - tr, x1 - st, y1), (x0 + st, l0, x1 - st, l1), (x0 + st, y0, x1 - st, y0 + br)): box(p_[0], p_[1], a, p_[2], p_[3], c, m, 0, name='skin')
        raised_panel(x0 + st, x1 - st, l1, y1 - tr, zf, sg, m); raised_panel(x0 + st, x1 - st, y0 + br, l0, zf, sg, m)
        lever(x1 - 2.375, y0 + 35.5, zf, sg, -1); lathe([(1.2, 0), (1.2, .3 * sg), (.9, .6 * sg), (0, .62 * sg)], (x1 - 2.375, y0 + 41, zf), 'satin', 24, 'z', 'deadbolt')
    box(x0 + .06, y0, -.4, x1 - .06, y1 - .06, .4, 'steel_d', 0, name='core')
    for a, c in ((x0, x0 + .06), (x1 - .06, x1)): box(a, y0, z0 + .06, c, y1, z1 - .06, m, 0, name='edge')
    box(x0, y1 - .06, z0 + .06, x1, y1, z1 - .06, m, 0, name='top edge'); box(x0 + .2, y0 - .05, z0 + .1, x1 - .2, y0 + .6, z1 - .1, 'rubber', 0, name='door bottom sweep')
    hinges(x0, H, z0, z1, (y1 - 9, y0 + 13, (y1 + y0 + 4) / 2))
    bevel_box(-7, y0 + 60, z0 - .25, 7, y0 + 66, z0 + .1, red, .05, 'riser room sign')
    for y in (y0 + 63.6, y0 + 61.4): box(-5.5, y, z0 - .27, 5.5, y + 1.0, z0 - .24, pale, 0, name='sign lettering')
    return save_fit(name, size, 'z', 1, G, 'Sprinkler riser room door, steel 2 raised panels, 1 hr (A5.5 d0)', blend_name='riser_door')


def door_frame(name, W, H, D, ext):
    """W, H, D: the frame record (inches): doorway plus the shim space, doorway plus the head, the wall with its drywall."""
    reset(); w = W - .12 / IN; h = H - .06 / IN; x0, x1 = -w / 2, w / 2; yb = -H / 2; yt = yb + h; zA, zB = -D / 2, D / 2
    m = 'alabaster'; j = .75
    for a, b in ((x0 - j, x0), (x1, x1 + j)): box(a, yb, zA, b, yt, zB, m, 0, name='side jamb')
    box(x0 - j, yt, zA, x1 + j, yt + j, zB, m, 0, name='head jamb')
    zs = -.9      # door stop, on the side away from the swing
    for a, b in ((x0, x0 + .375), (x1 - .375, x1)): bevel_box(a, yb, zs - 1.25, b, yt - .375, zs, m, .05, 'stop')
    bevel_box(x0, yt - .375, zs - 1.25, x1, yt, zs, m, .05, 'head stop')
    box(x1 - .02, yb + 34.5, -.6, x1, yb + 36.9, .6, 'satin', 0, name='strike plate')
    for side in (1, -1):
        zf = side * D / 2
        if ext and side == ext:      # breezeway trim, 5/4 thick
            t = 1.0; a, c = sorted((zf, zf + side * t))
            for p, q in ((x0 - j - 3.5 - .25, x0 - .25), (x1 + .25, x1 + j + 3.5 + .25)): bevel_box(p, yb, a, q, yt + .25, c, 'trim_ext', .05, 'jamb trim')
            hb, ht = yt + .25, yt + .25 + 5.5
            bevel_box(x0 - j - 4.5, hb, a, x1 + j + 4.5, ht, c, 'trim_ext', .05, 'head trim')
            pts = [(ht, zf), (ht, zf + side * (t + 1.5)), (ht + .9, zf + side * (t + 1.5)), (ht + 1.3, zf + side * .3), (ht + 1.3, zf)]
            prism_yz(pts, x0 - j - 5.25, x1 + j + 5.25, 'trim_ext', 'cap trim', bevel=.05)
            prism_yz([(ht + 1.26, zf - side * .1), (ht + 1.34, zf - side * .1), (ht + 1.34, zf + side * (t + 1.6)), (ht + 1.26, zf + side * (t + 1.6))], x0 - j - 5.3, x1 + j + 5.3, 'alum', 'head flashing')
        else:                        # interior casing: 1x4 sides, 1x6 head
            t = .75; a, c = sorted((zf, zf + side * t))
            for p, q in ((x0 - .25 - 3.5, x0 - .25), (x1 + .25, x1 + .25 + 3.5)):
                prism_xy([(p, yb), (q, yb), (q, yt + .25), (p, yt + .25)], a, c, m, 'casing', bevel=.06)
            prism_xy([(x0 - 4.5, yt + .25), (x1 + 4.5, yt + .25), (x1 + 4.5, yt + 5.75), (x0 - 4.5, yt + 5.75)], a, c, m, 'head casing', bevel=.06)
    return save_fit(name, (W * IN, H * IN, D * IN), 'z', 1, G, 'Door frame and casing (interior finish schedule; entry trim C3/D3, A5.5)', blend_name='door_frame_entry' if ext else 'door_frame')


def build(name, size):
    W, H, D = (v / IN for v in size); k = name.split('__')[1]
    if name.startswith('interior_door'): return interior_door(name, W, H, k[-1], size)
    if name.startswith('entry_door'):
        b, face = re.match(r'b(\d+)([ab])', k).groups(); return entry_door(name, W, H, k[-1], b, face, size)
    if name.startswith('riser_door'): return riser_door(name, W, H, size)
    if name.startswith('door_frame'):
        ext = 1 if k.endswith('ep') else -1 if k.endswith('en') else 0; return door_frame(name, W, H, D, ext)


if __name__ == '__main__':
    want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    seen = {}
    for e in elements():
        f = e.get('fixture', '')
        if e['category'] in ('interior_doors', 'ext_unit_doors', 'door_frames', 'riser_door') and '__' in f and f not in seen and (not want or f in want):
            seen[f] = e['size']
    tris = 0
    for f, s in sorted(seen.items()): tris += build(f, s)
    print('DOORS', len(seen), 'models,', tris, 'triangles')
