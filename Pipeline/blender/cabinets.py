"""Cabinets at the exact sizes of the plans: Master Woodcraft Ravello, recessed panel, Dover White, nickel pulls (G1.1).
blender -b -P cabinets.py -- <name ...>   name: cab_b_24x35x24 (base) or cab_u_30x30x12 (wall), inches wide x high x deep."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *

def door(x0, y0, x1, y1, z, rail=2.25):
    r = min(rail, (x1 - x0) * .28, (y1 - y0) * .3)
    for a, b, c, d, n in ((x0, y0, x0 + r, y1, 'stile'), (x1 - r, y0, x1, y1, 'stile'), (x0 + r, y0, x1 - r, y0 + r, 'rail'), (x0 + r, y1 - r, x1 - r, y1, 'rail')): box(a, b, z, c, d, z + .75, 'dover', .06, 2, n)
    box(x0 + r - .1, y0 + r - .1, z, x1 - r + .1, y1 - r + .1, z + .38, 'dover', 0, name='panel')

def pull(x, y, z, vert, L=5):
    d = (0, L / 2) if vert else (L / 2, 0); tube([(x - d[0], y - d[1], z + 1.2), (x + d[0], y + d[1], z + 1.2)], .2, 'nickel', 10, 'pull')
    for s in (-.75, .75): cyl((x + s * d[0], y + s * d[1], z), (x + s * d[0], y + s * d[1], z + 1.2), .17, 'nickel', 8, name='post')

def cabinet(name):
    _, k, dims = name.split('_'); W, H, D = map(int, dims.split('x')); w, z = W / 2, D / 2 - .75; y0 = 4.5 if k == 'b' else 0
    box(-w, y0, -D / 2, w, H, z - .02, 'dover', .04, 1, 'box')
    if k == 'b': box(-w, 0, -D / 2, w, y0, z - 2.5, 'dover', 0, name='toe kick')
    g = .06 if W < 9 else .25; top = H - .25; n = 2 if W >= 24 else 1; e = [-w + g + i * (2 * w - 2 * g) / n for i in range(n + 1)]
    if k == 'b' and W >= 9:
        box(-w + g, top - 5.5, z, w - g, top, z + .75, 'dover', .08, 2, 'drawer front'); pull(0, top - 2.75, z + .75, False); top -= 5.75
    for i in range(n):
        a, b = e[i] + (.06 if i else 0), e[i + 1] - (.06 if i < n - 1 else 0); door(a, y0 + .25, b, top, z)
        if W >= 9: pull(b - 1.1 if i == 0 else a + 1.1, top - 4 if k == 'b' else y0 + 4.2, z + .75, True)
    save(name, W, H, D, 'Cabinets', 'Sheets A6.0 to A6.2 and G1.1: Ravello recessed panel, Dover White')

for q in sys.argv[sys.argv.index('--') + 1:]: reset(); cabinet(q)
