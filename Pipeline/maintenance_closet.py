"""Building 14's maintenance building: the utility closet in its back corner as the construction set draws it (A1.1, detail 5 to
7/A5.3A, M2.2, P2.1, E2.4 of 10.23.26). The heat pump water heater of the architect's model stood on a low platform in an open closet;
now a 38 gallon heater stands on the floor under a 3'-4" platform that carries a vertical packaged unit (AC-1), which breathes through
a louver in the east wall and draws its return air through the louver over the closet's access door.

Plan feet as in finishout.M_DEVICES: x to the right along the front, z to the back, from the building's middle.
"""
import numpy as np
from meshout import box_tris
from casework import cylinder

FT, IN = .3048, .0254
WALL, TRIM, PLY, STEEL, GRILLE, HEATER = (1, 1, 1, 1), (.929, .918, .878, 1), (.80, .66, .44, 1), (.74, .75, .76, 1), (.62, .64, .66, 1), (.83, .84, .85, 1)
X0, X1, Z0, Z1 = 8.33, 11.68, 7.67, 10.68      # inside the closet
DX0, DX1, DH = 8.80, 11.30, 7.0      # access door 2'-6" x 7'-0"


def box(W, x0, z0, h0, x1, z1, h1):
    """Plan feet and height in feet to the building's model meters."""
    X = lambda x: W + (x + 12) * FT; Y = lambda z: 10.985 - z * FT
    return box_tris(X(min(x0, x1)), Y(max(z0, z1)), h0 * FT, X(max(x0, x1)), Y(min(z0, z1)), h1 * FT)


def clear(name, groups, W):
    """Takes the old closet walls, platform and heater out of the architect's parts."""
    if name not in ('Partitions', 'Fixtures'): return groups
    X = W + (7.2 + 12) * FT; out = []
    for t, c in groups:
        t = np.asarray(t); t = t[t[:, :, 0].mean(1) < X]
        if len(t): out.append((t, c))
    return out


def build(B, W):
    b = lambda *q: box(W, *q); kw = dict(trust='plans'); H = 9.04; w = 3.75 / 12
    B.mesh('EX', 'drywall', 'hm', [(np.concatenate([b(X0 - w, Z0 - w, 0, X0, Z1, H), b(X0, Z0 - w, 0, DX0, Z0, H), b(DX1, Z0 - w, 0, X1, Z0, H), b(DX0, Z0 - w, DH, DX1, Z0, H)]), WALL)], tags=['Utility closet walls'], **kw)
    # platform 3'-4" high on 2x4 legs and rim
    legs = [b(x, z, 0, x + .29, z + .125, 3.21) for x in (X0 + .02, X1 - .31) for z in (Z0 + .05, Z1 - .15)]
    B.mesh('EX', 'pavilion_structure', 'hf', [(np.concatenate([b(X0, Z0 + .03, 3.27, X1, Z1, 3.333), b(X0, Z0 + .03, 2.98, X1, Z0 + .155, 3.27), b(X0, Z1 - .125, 2.98, X1, Z1, 3.27)] + legs), PLY)], tags=['Platform for AC-1, 3\'-4" high'], **kw)
    X = lambda x: W + (x + 12) * FT; Y = lambda z: 10.985 - z * FT; cx, cz = 9.95, 9.25
    B.mesh('EX', 'struct_plumbing', 'hf', [(cylinder(X(cx), Y(cz), 11.5 * IN, .04, 34 * IN, 28), HEATER), (cylinder(X(cx), Y(cz), 13 * IN, 0, .05, 28), (.35, .36, .37, 1)), (cylinder(X(cx - .33), Y(cz), .011, 34 * IN, 37 * IN, 8), (.72, .45, .20, 1)), (cylinder(X(cx + .33), Y(cz), .011, 34 * IN, 37 * IN, 8), (.72, .45, .20, 1))], tags=['Water heater P-24, 38 gal electric, under the platform'], trust='assumed')
    ac = (9.0, 8.35, 3.36, 10.95, 10.05, 7.0)
    B.mesh('EX', 'struct_hvac', 'hf', [(b(*ac), STEEL), (np.concatenate([b(ac[0] + .15, ac[1] - .02, h, ac[3] - .15, ac[1], h + .05) for h in np.arange(3.7, 5.2, .12)]), GRILLE), (b(ac[3], 8.4, 3.5, 11.70, 10.0, 6.05), GRILLE)], tags=['AC-1: Island Aire EZVA24 vertical packaged unit on the platform, 8 in. wall plenum'], trust='assumed')
    # the architect's model had an outside door here; the construction set closes the wall around the louver
    gap = lambda x0, x1: np.concatenate([b(x0, 7.62, 0, x1, 10.13, 3.42), b(x0, 7.62, 6.10, x1, 10.13, 7.0), b(x0, 7.62, 3.42, x1, 8.36, 6.10), b(x0, 10.04, 3.42, x1, 10.13, 6.10)])
    bat = lambda z, h0, h1: b(12.0, z - .0625, h0, 12.055, z + .0625, h1)
    B.mesh('EX', 'pavilion_structure', 'hm', [(gap(11.62, 11.98), PLY)], tags=['Wall around the AC-1 louver'], **kw)
    B.mesh('EX', 'struct_trim', 'hm', [(np.concatenate([gap(11.98, 12.01), bat(7.98, .59, 7.0)] + [bat(z, *h) for z in (8.78, 9.58) for h in ((.59, 3.42), (6.10, 7.0))]), WALL)], tags=['Hardie panel and battens around the AC-1 louver'], **kw)
    # louver outside, 20 in. wide and 32 in. high, painted to match the siding
    o = 12.06; B.mesh('EX', 'struct_hvac', 'hf', [(np.concatenate([b(11.98, 8.36, 3.42, o + .05, 8.44, 6.10), b(11.98, 9.96, 3.42, o + .05, 10.04, 6.10), b(11.98, 8.44, 3.42, o + .05, 9.96, 3.50), b(11.98, 8.44, 6.02, o + .05, 9.96, 6.10)] + [b(11.98, 8.44, h, o + .03, 9.96, h + .055) for h in np.arange(3.55, 6.0, .16)]), (.94, .92, .86, 1)), (b(11.99, 8.44, 3.50, 12.03, 9.96, 6.02), (.12, .12, .12, 1))], tags=['Louver for AC-1, 20 x 32 in.'], **kw)
    # access door: 5-1/2 in. base, 4'-1" flat panel, return louver on top
    zf = Z0 - w; d0, d1 = zf - .06, zf; base, panel = 5.5 / 12, 5.5 / 12 + 49 / 12; lo = panel + (DH - panel - 22.5 / 12) / 2
    G = [b(DX0 - .29, d0 - .02, 0, DX0, d1, DH + .29), b(DX1, d0 - .02, 0, DX1 + .29, d1, DH + .29), b(DX0, d0 - .02, DH, DX1, d1, DH + .29), b(DX0, d0, 0, DX1, d1, base), b(DX0 + .02, d0 + .01, base + .02, DX1 - .02, d1 + .08, DH - .02)]
    m = (DX0 + DX1) / 2; lw = 23.25 / 24
    B.mesh('EX', 'struct_hvac', 'hf', [(np.concatenate(G), TRIM), (np.concatenate([b(m - lw, d0 - .01, h, m + lw, d0 + .02, h + .06) for h in np.arange(lo, lo + 22.5 / 12, .11)]), GRILLE), (b(DX0 + .12, d0 - .10, 3.0, DX0 + .16, d0 + .01, 3.4), (.55, .55, .54, 1))], tags=['Utility closet access panel 2\'-6" x 7\'-0" with return air louver'], **kw)
