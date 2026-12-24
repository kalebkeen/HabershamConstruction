"""Windows and patio doors in fine detail, one model for each shape the architect's model has.

Window: Andersen 200 Series double hung, white, simulated divided lites with 7/8 in. muntins and a shadow bar,
2-1/4 in. historical sill (window schedule and note, A5.4 of each building, construction set 10.23.26). The lites are each
building's own: 4 over 4 on 7, 2 over 2 on 8, 11, 14 and 15, 2 over 1 on 9, 10, 12 and 13 (the record's "lites", set by
window_schedule.py). First floor: w1 is a 3056 under a 15 in. transom of two lites with a 1-1/2 in. mull behind its trim, w2 (end walls)
a 2430 casement. Sash locks and lift handles: the 200 Series standard hardware, white. Window opening control devices
(2nd and 3rd floor windows, A5.4 note 8; Phase 1 WOCD submittal) on the jambs. Half insect screen outside.
Exterior trim per A5.4 details A1-A3 / B1-B3: 5/4 jamb trim, 5/4x6 head with a 5/4x4 cap at 10 degrees and metal
flashing, 5/4x3 PT sill at 10 degrees (SW Charleston White). Interior: 1x4 casing, 1x6 head extending 3/4 in. past
the casing, 5/4x2 wood stool extending 1-1/2 in. past the casing, 1x4 apron, wood return in the opening (SW 7008
Alabaster).
Patio doors: fiberglass French doors, 1 raised panel, 3/4 glass with simulated divided lites (A5.5 d2/d6/d10,
elevations 1/A5.5), painted the building's door color outside and white inside (G1.1), satin nickel lever and single cylinder deadbolt (note 2.2), ADA aluminum threshold (C1/D1).
One leaf is fixed (A5.5: "French style, w/ one side inoperable"); the floor plans show which, unit by unit (../patio_doors.csv,
read by ../read_patio_doors.py), and that the other opens outward. So each shape makes four models: <shape>__openr and __openl, the
frame with its fixed leaf (the right or the left one works, seen from outside), and <shape>__leafr and __leafl, the working leaf in a
box of its own. Where the leaf sits goes to ../patio_leaf_boxes.json; run ../patio_leaves.py after this script.

Each model replaces one hg- shape: it is fitted to where that shape's frame, glass and trim stood.
blender -b -P windows.py [-- hg-name ...]
"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from finish_colors import DOORS

G = 'Windows and patio doors'
NOTE = __doc__.split('\n\n')[1] if False else ''


def survey(fixture, size):
    """Where the old shape's frame, glass and trim stood: model inches (x along, y up, z out) and the mapping."""
    parts, P, C = old_parts(fixture, size)
    frame = next(v for k, v in parts.items() if abs(k[0] - .93) < .01)
    trim = next(v for k, v in parts.items() if abs(k[0] - 1) < .01)
    thin = 'x' if size[0] < size[2] else 'z'; ax = 0 if thin == 'x' else 2
    # outside is the side the upper sash (a patio door's upper panel) stands on; the frame's middle is no guide: it
    # lies a little to the room side of the shape's center in most of them
    y = frame[:, 1]; out = 1 if frame[y > np.percentile(y, 75), ax].mean() > frame[y < np.percentile(y, 25), ax].mean() else -1
    R = frame_of(size, thin, out)
    to = lambda q: (q @ R) / IN      # record meters -> model inches (R is a rotation)
    F, T = to(frame), to(trim)
    return dict(thin=thin, out=out, fx=(F[:, 0].min(), F[:, 0].max()), fy=(F[:, 1].min(), F[:, 1].max()), fz=(F[:, 2].min(), F[:, 2].max()),
                tx=(T[:, 0].min(), T[:, 0].max()), ty=(T[:, 1].min(), T[:, 1].max()), tz=(T[:, 2].min(), T[:, 2].max()))


def sdl(x0, x1, y0, y1, zc, cols, rows, gt, outside='vinyl'):
    """Simulated divided lites: 7/8 in. bars on both faces of the glass and a dark spacer bar between the panes."""
    w = .875
    for k in range(1, cols):
        x = x0 + (x1 - x0) * k / cols
        for s in (1, -1): prism_zx([(zc + s * gt / 2, x - w / 2), (zc + s * gt / 2, x + w / 2), (zc + s * (gt / 2 + .3), x + .2), (zc + s * (gt / 2 + .3), x - .2)][::s], y0, y1, outside if s > 0 else 'vinyl', 'muntin')
        box(x - .3, y0, zc - gt / 2 + .1, x + .3, y1, zc + gt / 2 - .1, 'shadow', 0, name='shadow bar')
    for k in range(1, rows):
        y = y0 + (y1 - y0) * k / rows
        for s in (1, -1): prism_yz([(y - w / 2, zc + s * gt / 2), (y + w / 2, zc + s * gt / 2), (y + .2, zc + s * (gt / 2 + .3)), (y - .2, zc + s * (gt / 2 + .3))][::-s], x0, x1, outside if s > 0 else 'vinyl', 'muntin')
        box(x0, y - .3, zc - gt / 2 + .1, x1, y + .3, zc + gt / 2 - .1, 'shadow', 0, name='shadow bar')


def sash(x0, x1, y0, y1, z0, z1, bottom_rail, top_rail, cols, rows, lifts=False):
    """A sash: stiles, rails, glass and its divided lites. z0..z1 its depth."""
    st = 2.25; zc = (z0 + z1) / 2; gt = .75
    for a, b in ((x0, x0 + st), (x1 - st, x1)): bevel_box(a, y0, z0, b, y1, z1, 'vinyl', .08, 'stile')
    bevel_box(x0 + st, y0, z0, x1 - st, y0 + bottom_rail, z1, 'vinyl', .08, 'bottom rail')
    bevel_box(x0 + st, y1 - top_rail, z0, x1 - st, y1, z1, 'vinyl', .08, 'top rail')
    gx0, gx1, gy0, gy1 = x0 + st, x1 - st, y0 + bottom_rail, y1 - top_rail
    for s in (1, -1):      # glazing bead
        box(gx0, gy0, zc + s * gt / 2, gx0 + .35, gy1, zc + s * (gt / 2 + .35), 'vinyl', 0, name='bead'); box(gx1 - .35, gy0, zc + s * gt / 2, gx1, gy1, zc + s * (gt / 2 + .35), 'vinyl', 0, name='bead')
        box(gx0 + .35, gy0, zc + s * gt / 2, gx1 - .35, gy0 + .35, zc + s * (gt / 2 + .35), 'vinyl', 0, name='bead'); box(gx0 + .35, gy1 - .35, zc + s * gt / 2, gx1 - .35, gy1, zc + s * (gt / 2 + .35), 'vinyl', 0, name='bead')
    box(gx0, gy0, zc - .02, gx1, gy1, zc + .02, 'glass', 0, name='glass')
    sdl(gx0 + .35, gx1 - .35, gy0 + .35, gy1 - .35, zc, cols, rows, gt)
    return gx0, gx1, gy0, gy1


GRID = {'4': (2, 2), '2': (2, 1), '1': (1, 1)}      # lites of a sash: (columns, rows)


def double_hung(s, up_l, lo_l, wocd=True):
    x0, x1 = s['fx']; y0, y1 = s['fy']; zi, zo = s['fz']; W = x1 - x0
    jamb = 1.25; head = 1.5; sill_h = 1.75
    # frame: head, jambs, sloped sill with the 2-1/4 in. historical sill nose outside
    for a, b in ((x0, x0 + jamb), (x1 - jamb, x1)): bevel_box(a, y0 + sill_h - .5, zi, b, y1 - head, zo, 'vinyl', .1, 'frame jamb')
    bevel_box(x0, y1 - head, zi, x1, y1, zo, 'vinyl', .1, 'frame head')
    prism_yz([(y0, zi), (y0, zo + 1.4), (y0 + .9, zo + 1.4), (y0 + 1.25, zo), (y0 + sill_h, zi + 1.0), (y0 + sill_h, zi)], x0 - .4, x1 + .4, 'vinyl', 'frame sill', bevel=.08)
    # jamb liners and parting stop
    ix0, ix1 = x0 + jamb, x1 - jamb; D = zo - zi
    for a, b in ((ix0, ix0 + .3), (ix1 - .3, ix1)): box(a, y0 + sill_h, zi + .2, b, y1 - head, zo - .2, 'liner', 0, name='jamb liner')
    zm = zi + D * .5
    for a, b in ((ix0 + .3, ix0 + .55), (ix1 - .55, ix1 - .3)): box(a, y0 + sill_h, zm - .2, b, y1 - head, zm + .2, 'vinyl', 0, name='parting stop')
    # sashes: the upper one in the outer run, the lower one in the inner run, meeting 1 in. overlapped
    sx0, sx1 = ix0 + .3, ix1 - .3; ymid = (y0 + sill_h + y1 - head) / 2; t = min(1.375, D * .42)
    lo = (zi + .25, zi + .25 + t); up = (zo - .25 - t, zo - .25)
    sash(sx0, sx1, ymid - .75, y1 - head - .1, *up, 1.6, 2.25, *GRID[up_l])
    g = sash(sx0, sx1, y0 + sill_h - .1, ymid + .75, *lo, 3.0, 1.6, *GRID[lo_l])
    bevel_box(sx0 + 2.25, ymid + .6, lo[0] - .25, sx1 - 2.25, ymid + .9, lo[0], 'vinyl', .05, 'check rail')
    # sash locks (two on wide units) and lift handles, white
    n = 2 if W > 28 else 1
    for k in range(n):
        cx = (x0 + x1) / 2 + (0 if n == 1 else (-1 if k == 0 else 1) * W / 4.2)
        bevel_box(cx - 1.4, ymid + .75, lo[0] - .1, cx + 1.4, ymid + 1.0, lo[0] + .95, 'vinyl', .08, 'lock keeper')
        bevel_box(cx - 1.1, ymid + .75 - .05, lo[0] - .55, cx + 1.1, ymid + .95, lo[0] - .05, 'vinyl', .1, 'sash lock')
        cyl((cx + .9, ymid + .95, lo[0] - .3), (cx + .9, ymid + 1.25, lo[0] - .3), .32, 'vinyl', 12, name='lock lever')
        hx = (x0 + x1) / 2 + (-1 if k == 0 else 1) * W / 4.2 if n == 2 else (x0 + x1) / 2
        prism_yz([(y0 + sill_h + .6, lo[0]), (y0 + sill_h + .6, lo[0] - .7), (y0 + sill_h + 1.1, lo[0] - .9), (y0 + sill_h + 1.6, lo[0] - .7), (y0 + sill_h + 1.6, lo[0])], hx - 1.6, hx + 1.6, 'vinyl', 'lift handle', bevel=.1)
    if wocd:       # window opening control devices, in the jamb liners about 4 in. above the meeting rail
        for xx in (ix0 + .3, ix1 - .9):
            bevel_box(xx, ymid + 4, zi + .3, xx + .6, ymid + 6.2, zi + 1.0, 'vinyl', .08, 'opening control device')
    # half screen outside, over the lower sash
    zs = zo + .15
    for a, b in ((sx0, sx0 + .6), (sx1 - .6, sx1)): box(a, y0 + sill_h, zs, b, ymid + 1, zs + .35, 'sframe', 0, name='screen frame')
    for a, b in ((y0 + sill_h, y0 + sill_h + .6), (ymid + .4, ymid + 1)): box(sx0 + .6, a, zs, sx1 - .6, b, zs + .35, 'sframe', 0, name='screen frame')
    box(sx0 + .6, y0 + sill_h + .6, zs + .15, sx1 - .6, ymid + .4, zs + .2, 'screen', 0, name='screen')
    return y0 + sill_h


def transom(s, y0, y1):
    """The fixed 15 in. unit over the double hung and the mull between them (A3a/A5.4), trimmed on both faces."""
    x0, x1 = s['fx']; zi, zo = s['fz']; te = s['tz'][1]; wall = s['tz'][0] + .75; m = y0
    for a, b in ((x0, x0 + 1.25), (x1 - 1.25, x1)): bevel_box(a, m, zi, b, y1, zo, 'vinyl', .1, 'transom jamb')
    for a, b in ((m, m + 1.25), (y1 - 1.25, y1)): bevel_box(x0 + 1.25, a, zi, x1 - 1.25, b, zo, 'vinyl', .1, 'transom rail')
    zc = zo - 1.4; gx0, gx1, gy0, gy1 = x0 + 1.25, x1 - 1.25, m + 1.25, y1 - 1.25
    for sg in (1, -1):
        for a, b, c, d in ((gx0, gy0, gx0 + .4, gy1), (gx1 - .4, gy0, gx1, gy1), (gx0 + .4, gy0, gx1 - .4, gy0 + .4), (gx0 + .4, gy1 - .4, gx1 - .4, gy1)):
            box(a, b, zc + sg * .375, c, d, zc + sg * .8, 'vinyl', 0, name='transom bead')
    box(gx0, gy0, zc - .02, gx1, gy1, zc + .02, 'glass', 0, name='glass'); sdl(gx0 + .4, gx1 - .4, gy0 + .4, gy1 - .4, zc, 2, 1, .75)
    box(x0, m - 1.5, zi, x1, m, zo, 'vinyl', 0, name='mull')
    bevel_box(x0 - .1, m - 2.1, zo - .1, x1 + .1, m + .6, max(te - .1, zo + .4), 'trim_ext', .05, 'mull trim'); bevel_box(x0, m - 2.5, wall - .72, x1, m + 1.0, zi + .02, 'trim_int', .05, 'mull casing')


def casement(s, rows):
    """One outswinging sash, two lites wide (w2), its crank and lock inside, full screen on the room side."""
    x0, x1 = s['fx']; y0, y1 = s['fy']; zi, zo = s['fz']; jamb = 1.25; sill_h = 1.75
    for a, b in ((x0, x0 + jamb), (x1 - jamb, x1)): bevel_box(a, y0 + sill_h - .5, zi, b, y1 - 1.25, zo, 'vinyl', .1, 'frame jamb')
    bevel_box(x0, y1 - 1.25, zi, x1, y1, zo, 'vinyl', .1, 'frame head')
    prism_yz([(y0, zi), (y0, zo + 1.4), (y0 + .9, zo + 1.4), (y0 + 1.25, zo), (y0 + sill_h, zi + 1.0), (y0 + sill_h, zi)], x0 - .4, x1 + .4, 'vinyl', 'frame sill', bevel=.08)
    ix0, ix1, iy0, iy1 = x0 + jamb + .1, x1 - jamb - .1, y0 + sill_h, y1 - 1.35
    sash(ix0, ix1, iy0, iy1, zo - 1.6, zo - .15, 2.25, 2.25, 2, rows)
    for a, b, c, d in ((ix0, iy0, ix0 + .6, iy1), (ix1 - .6, iy0, ix1, iy1), (ix0 + .6, iy0, ix1 - .6, iy0 + .6), (ix0 + .6, iy1 - .6, ix1 - .6, iy1)): box(a, b, zi + .3, c, d, zi + .65, 'sframe', 0, name='screen frame')
    box(ix0 + .6, iy0 + .6, zi + .45, ix1 - .6, iy1 - .6, zi + .5, 'screen', 0, name='screen')
    cx = x0 + (x1 - x0) * .3; bevel_box(cx - 1.6, y0 + sill_h - .1, zi - .5, cx + 1.6, y0 + sill_h + .7, zi + .25, 'vinyl', .1, 'crank cover')
    tube([(cx, y0 + sill_h + .4, zi - .4), (cx + .6, y0 + sill_h + .5, zi - 1.0), (cx + 2.6, y0 + sill_h + .4, zi - 1.0)], .2, 'vinyl', 8, 'crank'); cyl((cx + 2.6, y0 + sill_h + .4, zi - 1.0), (cx + 2.6, y0 + sill_h + 1.2, zi - 1.0), .28, 'vinyl', 10, name='crank knob')
    bevel_box(x1 - jamb + .2, (y0 + y1) / 2 - 1.8, zi - .35, x1 - .3, (y0 + y1) / 2 + 1.8, zi + .05, 'vinyl', .1, 'sash lock')
    return y0 + sill_h


def ext_return(x0, x1, y0, y1, zo, back, tx0, tx1, head_bot, sill=True):
    """The trim's return from its back to the frame, outside: no framing shows between the two."""
    if back <= zo: return
    for a, b in ((tx0 + .5, x0 + .1), (x1 - .1, tx1 - .5)): box(a, y0 - .3 * sill, zo - .3, b, head_bot + .3, back + .1, 'trim_ext', 0, name='trim return')
    box(x0 + .1, y1 - .1, zo - .3, x1 - .1, head_bot + .3, back + .1, 'trim_ext', 0, name='trim return head')
    if sill: box(x0 + .1, y0 - .5, zo - .3, x1 - .1, y0 + .05, back + .1, 'trim_ext', 0, name='trim return sill')


def trim(s, y_stool, head_only=False):
    x0, x1 = s['fx']; y0, y1 = s['fy']; zi, zo = s['fz']; tx0, tx1 = s['tx']; ty0, ty1 = s['ty']; ti, te = s['tz']
    # --- exterior: 5/4 jamb trim, 5/4x6 head under a 5/4x4 cap at 10 degrees, PT sill at 10 degrees
    face = te; back = te - 1.0
    cap_top = ty1; cap_bot = cap_top - 1.3; head_top = cap_bot; head_bot = max(y1 + .25, head_top - 5.5)
    for a, b in ((tx0, x0 - .25), (x1 + .25, tx1)): bevel_box(a, y0 - .1, back, b, head_bot, face, 'trim_ext', .05, 'jamb trim')
    bevel_box(tx0, head_bot, back, tx1, head_top, face, 'trim_ext', .05, 'head trim')
    tan = math.tan(math.radians(10))
    prism_yz([(cap_bot, back), (cap_bot, face + 1.5), (cap_bot + .9, face + 1.5), (cap_top, back + .3), (cap_top, back)], tx0 - .75, tx1 + .75, 'trim_ext', 'cap trim', bevel=.05)
    prism_yz([(cap_bot + .25, face + 1.2), (cap_bot + .25, face + 1.32), (cap_bot + .45, face + 1.32), (cap_bot + .45, face + 1.2)], tx0 - .7, tx1 + .7, 'shadow', 'drip kerf')
    prism_yz([(cap_top - .05, back - .1), (cap_top + .04, back - .1), (cap_top + .04 + (face + 1.5 - back) * tan * .2, face + 1.5), (cap_top - .05, face + 1.5)], tx0 - .8, tx1 + .8, 'alum', 'head flashing')
    sill_top = y0 - .1; sb = ty0
    prism_yz([(sb, back), (sb, face + 1.5), (sb + .4, face + 1.5), (sill_top, back + .5), (sill_top, back)], tx0 - .5, tx1 + .5, 'trim_ext', 'sill trim', bevel=.05)
    ext_return(x0, x1, y0, y1, zo, back, tx0, tx1, head_bot)
    # --- interior: wood return, casing, stool and apron
    wall = ti + .75      # drywall face behind the casing
    for a, b in ((x0 - .75, x0), (x1, x1 + .75)): box(a, y_stool, wall - .02, b, y1 + .75, zi, 'trim_int', 0, name='wood return')
    box(x0 - .75, y1, wall - .02, x1 + .75, y1 + .75, zi, 'trim_int', 0, name='wood return head')
    for a, b in ((x0 - .25 - 3.5, x0 - .25), (x1 + .25, x1 + .25 + 3.5)):
        prism_xy([(a, y_stool + 1.0), (b, y_stool + 1.0), (b, y1 + .25), (a, y1 + .25)], ti, wall, 'trim_int', 'casing', bevel=.06)
    prism_xy([(x0 - 4.5, y1 + .25), (x1 + 4.5, y1 + .25), (x1 + 4.5, y1 + 5.75), (x0 - 4.5, y1 + 5.75)], ti, wall, 'trim_int', 'head casing', bevel=.06)
    bevel_box(x0 - 5.25, y_stool, ti - 1.25, x1 + 5.25, y_stool + 1.0, zi, 'trim_int', .12, 'stool')
    prism_xy([(x0 - 3.75, y_stool - 3.5), (x1 + 3.75, y_stool - 3.5), (x1 + 3.75, y_stool), (x0 - 3.75, y_stool)], ti, wall, 'trim_int', 'apron', bevel=.06)


def window(fixture, size, lites):
    reset(); s = survey(fixture, size); (a, b), kind = lites.split()[0].split('/'), (lites.split() + [''])[1]
    if kind == 'casement': ys = casement(s, 1 if b == '1' else 2)
    elif kind == 'transom':
        y0, y1 = s['fy']; m = y1 - 15; ys = double_hung(dict(s, fy=(y0, m - 1.5)), a, b, wocd=False); transom(s, m, y1)
    else: ys = double_hung(s, a, b)
    trim(s, ys)
    return save_fit(fixture, size, s['thin'], s['out'], G, 'Andersen 200 Series, ' + lites + ' SDL; trim per A5.4. Fitted to the architect model opening ' + fixture, glass=True, blend_name='window_%dx%d_%s' % (round(s['fx'][1] - s['fx'][0]), round(s['fy'][1] - s['fy'][0]), lites.replace('/', 'over').replace(' ', '_')))


def french_leaf(x0, x1, y0, y1, z0, z1, door, active):
    """door: the color of the outside face; the room side is white."""
    st, tr, br, mr = 4.6, 4.6, 9.5, 5.0      # stiles, top rail, bottom rail, lock rail under the glass
    D = z1 - z0; zc = (z0 + z1) / 2; panel_top = y0 + br + (y1 - y0 - br - tr) * .25 - mr / 2      # 3/4 glass, a raised panel below
    def both(a, b, c, d, name):
        for u, v, m in ((z0, zc, 'vinyl'), (zc, z1, door)): bevel_box(a, b, u, c, d, v, m, .1, name)
    for a, b in ((x0, x0 + st), (x1 - st, x1)): both(a, y0, b, y1, 'stile')
    both(x0 + st, y1 - tr, x1 - st, y1, 'top rail'); both(x0 + st, y0, x1 - st, y0 + br, 'bottom rail'); both(x0 + st, panel_top, x1 - st, panel_top + mr, 'lock rail')
    # raised panel, both faces
    px0, px1, py0, py1 = x0 + st, x1 - st, y0 + br, panel_top
    for sg in (1, -1):
        zf = zc + sg * D / 2; zb = zc + sg * .45; m = door if sg > 0 else 'vinyl'
        loft([[(px0, py0, zb), (px1, py0, zb), (px1, py1, zb), (px0, py1, zb)], [(px0 + 1.4, py0 + 1.4, zf - sg * .05), (px1 - 1.4, py0 + 1.4, zf - sg * .05), (px1 - 1.4, py1 - 1.4, zf - sg * .05), (px0 + 1.4, py1 - 1.4, zf - sg * .05)]], m, 'raised panel', cap0=False, smooth=20)
        box(px0, py0, min(zc, zb), px1, py1, max(zc, zb), m, 0, name='panel core')
    gy0, gy1 = panel_top + mr, y1 - tr; gt = .9
    for sg in (1, -1):      # glazing frame
        for a, b, c_, d in ((px0, gy0, px0 + .5, gy1), (px1 - .5, gy0, px1, gy1), (px0 + .5, gy0, px1 - .5, gy0 + .5), (px0 + .5, gy1 - .5, px1 - .5, gy1)):
            box(a, b, zc + sg * gt / 2, c_, d, zc + sg * (D / 2 - .1), door if sg > 0 else 'vinyl', 0, name='glazing frame')
    box(px0, gy0, zc - .03, px1, gy1, zc + .03, 'glass', 0, name='glass')
    sdl(px0 + .5, px1 - .5, gy0 + .5, gy1 - .5, zc, 2, 3, gt, door)
    if active:     # satin nickel lever and deadbolt at the free stile; lever 36 in. up
        hx = x0 + st / 2 if active == 'left' else x1 - st / 2; hy = y0 + 36
        for sg in (1, -1):
            zf = zc + sg * D / 2
            lathe([(1.3, 0), (1.3, .15), (1.1, .3), (.45, .45), (.4, .9)], (hx, hy, zf), 'satin', 24, 'z', 'rose') if sg > 0 else lathe([(1.3, 0), (1.3, -.15), (1.1, -.3), (.45, -.45), (.4, -.9)], (hx, hy, zf), 'satin', 24, 'z', 'rose')
            d = -1 if hx > (x0 + x1) / 2 else 1
            tube([(hx, hy, zf + sg * .9), (hx, hy, zf + sg * 1.9), (hx + d * 1.0, hy, zf + sg * 2.4), (hx + d * 4.3, hy - .2, zf + sg * 2.3)], .32, 'satin', 10, 'lever')
            lathe([(1.15, 0), (1.15, .2 * sg), (.95, .55 * sg), (.7, .7 * sg)], (hx, hy + 5.5, zf), 'satin', 24, 'z', 'deadbolt')
        box(hx - .2, hy + 5.0, zf + .65, hx + .2, hy + 6.0, zf + .75, 'satin', 0, name='thumb turn')


def patio(fixture, size, bld):
    return sum(patio_part(fixture, size, bld, hand, part) for hand in ('right', 'left') for part in ('open', 'leaf'))


LEAVES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'patio_leaf_boxes.json')
BOXES = json.load(open(LEAVES)) if os.path.exists(LEAVES) else {}


def patio_part(fixture, size, bld, hand, part):
    """part 'open': the frame, its trim and the fixed leaf. 'leaf': the working one, x from the hinge to the free edge."""
    reset(); out = color('patio_b' + bld, hexrgb(DOORS[bld]), .45); s = survey(fixture, size)
    x0, x1 = s['fx']; y0, y1 = s['fy']; zi, zo = s['fz']; D = zo - zi
    jamb = 1.0; head = 1.0
    ix0, ix1 = x0 + jamb + .12, x1 - jamb - .12; mid = (ix0 + ix1) / 2
    lz0, lz1 = zi + (D - 1.75) / 2, zi + (D - 1.75) / 2 + 1.75
    ends = dict(left=(ix0, mid - .06), right=(mid + .06, ix1)); ly0, ly1 = y0 + .9, y1 - head - .12
    name = fixture + '__' + part + hand[0]; what = 'patio_door_%dx%d_b%s_%s_%s' % (round(x1 - x0), round(y1 - y0), bld, part, hand)
    if part == 'leaf':
        a, b = ends[hand]
        french_leaf(a, b, ly0, ly1, lz0, lz1, out, 'left' if hand == 'right' else 'right')      # hardware at the meeting stiles
        box(mid - .5, y0 + 1, lz1, mid + .5, y1 - head, lz1 + .3, out, 0, name='astragal')      # on the leaf that opens outward
        c, d = np.array([(a + b) / 2, (ly0 + ly1) / 2, (lz0 + lz1) / 2]), np.array([b - a, ly1 - ly0, lz1 - lz0])
        BOXES.setdefault(fixture, {})[hand] = dict(size=list(size), thin=s['thin'], out=s['out'], center=[round(float(v), 4) for v in c], box=[round(float(v), 4) for v in d])
        shift(*-c)
        return save_fit(name, (d * IN).tolist(), 'z', -1 if hand == 'right' else 1, G, 'Working leaf of the French patio door (A5.5; side from A1.1 to A1.3). ' + fixture, glass=True, blend_name=what)
    for a, b in ((x0, x0 + jamb), (x1 - jamb, x1)): bevel_box(a, y0, zi - .5, b, y1 - head, zo + .3, 'vinyl', .08, 'door jamb')
    bevel_box(x0, y1 - head, zi - .5, x1, y1, zo + .3, 'vinyl', .08, 'door head')
    prism_yz([(y0 - .4, zi - 1.5), (y0 - .4, zo + 2.2), (y0, zo + 2.2), (y0 + .5, zo + .2), (y0 + .9, zo), (y0 + .9, zi + .4), (y0 + .4, zi - 1.0)], x0 + jamb, x1 - jamb, 'alum', 'ADA threshold', bevel=.04)
    french_leaf(*ends['left' if hand == 'right' else 'right'], ly0, ly1, lz0, lz1, out, None)
    for yy in (y0 + 11, (y0 + y1) / 2, y1 - 11):       # hinges
        for xx in (ix0 - .1, ix1 + .1): box(xx - .1, yy - 2, lz0 + .6, xx + .1, yy + 2, lz0 + 1.6, 'satin', 0, name='hinge')
    for xx in (ix0 + 2.3 if hand == 'right' else ix1 - 2.3,):       # flush bolts on the fixed leaf, inside
        box(xx - .4, y1 - head - 8, lz0 - .1, xx + .4, y1 - head - 2, lz0, 'satin', 0, name='flush bolt')
    # trim: exterior casing, interior casing and head, wood return (no stool or apron at doors)
    tx0, tx1 = s['tx']; ty0, ty1 = s['ty']; ti, te = s['tz']; face, back = te, te - 1.0
    cap_top = ty1; cap_bot = cap_top - 1.3; head_bot = max(y1 + .25, cap_bot - 5.5)
    for a, b in ((tx0, x0 - .25), (x1 + .25, tx1)): bevel_box(a, y0, back, b, head_bot, face, 'trim_ext', .05, 'jamb trim')
    bevel_box(tx0, head_bot, back, tx1, cap_bot, face, 'trim_ext', .05, 'head trim')
    prism_yz([(cap_bot, back), (cap_bot, face + 1.5), (cap_bot + .9, face + 1.5), (cap_top, back + .3), (cap_top, back)], tx0 - .75, tx1 + .75, 'trim_ext', 'cap trim', bevel=.05)
    ext_return(x0, x1, y0, y1, zo, back, tx0, tx1, head_bot, sill=False)
    wall = ti + .75
    for a, b in ((x0 - .75, x0), (x1, x1 + .75)): box(a, y0, wall - .02, b, y1 + .75, zi - .5, 'trim_int', 0, name='wood return')
    box(x0 - .75, y1, wall - .02, x1 + .75, y1 + .75, zi - .5, 'trim_int', 0, name='wood return head')
    for a, b in ((x0 - .25 - 3.5, x0 - .25), (x1 + .25, x1 + .25 + 3.5)): prism_xy([(a, y0), (b, y0), (b, y1 + .25), (a, y1 + .25)], ti, wall, 'trim_int', 'casing', bevel=.06)
    prism_xy([(x0 - 4.5, y1 + .25), (x1 + 4.5, y1 + .25), (x1 + 4.5, y1 + 5.75), (x0 - 4.5, y1 + 5.75)], ti, wall, 'trim_int', 'head casing', bevel=.06)
    return save_fit(name, size, s['thin'], s['out'], G, 'Fiberglass French patio door without its working leaf, 1 raised panel, 3/4 glass SDL (A5.5). Fitted to the architect model opening ' + fixture, glass=True, blend_name=what)


if __name__ == '__main__':
    want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    done = {}
    for e in elements():
        if e['category'] not in ('windows', 'patio_doors') or not e.get('fixture', '').startswith('hg-') or e.get('leaf_of'): continue
        f = e['fixture'].split('__')[0]
        if f in done or (want and f not in want): continue
        done[f] = window(f, e['size'], e['lites']) if e['category'] == 'windows' else patio(f, e['size'], e['building'])
    json.dump(BOXES, open(LEAVES, 'w'), indent=1, sort_keys=True)
    print('WINDOWS AND PATIO DOORS', len(done), 'models,', sum(done.values()), 'triangles')
