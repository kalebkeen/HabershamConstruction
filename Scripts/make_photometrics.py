"""Writes what the viewer needs to light the fixtures of sheet E5.1 (bid set 07.24.26):

  Config/photometrics.json   one record per fixture type: lumens, color temperature, candela table
  Config/ies/<type>.ies      the same tables as IES files, for make_assets.bat

The set has no photometric plan and no light submittal has come in yet, so only L, WP and WP1 carry printed lumens. The other types list watts:
their lumens are taken from those watts (a 60 W lamp as 800 lm, 100 W as 1600, 12.5 W track heads as 900), and every beam shape is a plain
one for that kind of fixture. Replace them when the light fixture submittal arrives.   Run: py -3.12 Scripts\\make_photometrics.py
"""
import json, math, os
import numpy as np
PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
V, H = np.arange(0, 181, 5.0), np.arange(0, 181, 15.0)      # from straight down; from straight out

def lumens(t):
    v, h = np.arange(.5, 180, 1.0), np.arange(2.5, 180, 5.0); a, b = np.broadcast_arrays(np.clip(v[:, None] / 5, 0, len(V) - 1.0001), np.clip(h[None] / 15, 0, len(H) - 1.0001)); i, j = a.astype(int), b.astype(int); f, g = a - i, b - j
    I = (t[i, j] * (1 - f) + t[i + 1, j] * f) * (1 - g) + (t[i, j + 1] * (1 - f) + t[i + 1, j + 1] * f) * g
    return float((I * np.sin(np.radians(v))[:, None]).sum() * math.radians(1) * math.radians(5) * 2)

v, h = np.meshgrid(np.radians(V), np.radians(H), indexing='ij'); down = np.clip(np.cos(v), 0, None)
can, omni = down.copy(), np.ones_like(v)
shade = np.where(v < math.pi / 2, .55 + .45 * np.cos(v), .55 * np.clip(1 - (v - math.pi / 2) / 1.2, .15, 1))      # glass shade: most of it down
track = down ** 4
out = np.clip(.5 + .5 * np.cos(h), 0, 1)
lantern = (.35 + .65 * np.sin(v)) * (.35 + .65 * out)                                                        # on a wall: little goes back
pack = np.where(v < math.pi / 2, down ** .8 * (1 + 2.2 * np.sin(v) ** 2 * out ** 2), 0) * np.where(h > math.pi / 2, 1 - (h - math.pi / 2) / math.pi * 1.6, 1)
type2 = np.where(v < math.pi / 2, down ** .8 * (1 + 2.6 * np.sin(v) ** 2 * np.abs(np.sin(h * .9 + .25))), 0) * np.where(h > math.pi / 2, 1 - (h - math.pi / 2) / math.pi * 1.7, 1)
TYPES = {'A': (lantern, 500, 2700, 7, 'Type A wall lantern, 7 W'), 'C': (shade, 3200, 3000, 60, 'Type C vanity bar, 4 lamps, 60 W'), 'L': (can, 1000, 3000, 15, 'Type L 6 in downlight, 15 W, 1000 lm'), 'P': (shade, 1600, 3000, 100, 'Type P pendant, 100 W lamp'),
         'Q': (lantern, 800, 2700, 60, 'Type Q wall lantern, 60 W lamp'), 'T': (track, 3600, 3000, 60, 'Type T track, 4 heads, 60 W'), 'WP': (pack, 4900, 3000, 50, 'Type WP wall pack, 50 W, 4900 lm'), 'WP1': (type2, 3000, 3000, 40, 'Type WP1 breezeway wall pack, 40 W, 3000 lm, type II')}
os.makedirs(os.path.join(PROJECT, 'Config', 'ies'), exist_ok=True); J = dict(vertical=V.tolist(), horizontal=H.tolist(), types={}, packs={}, poles=[], es12=[], as_plotted={})
for k, (t, lm, cct, w, what) in TYPES.items():
    t = np.clip(t, 0, None); t[0] = t[0].mean(); t = t * lm / lumens(t)
    with open(os.path.join(PROJECT, 'Config', 'ies', k + '.ies'), 'w', newline='\r\n') as f:
        f.write(f'IESNA:LM-63-2002\n[TEST] from sheet E5.1\n[MANUFAC] see E5.1\n[LUMINAIRE] {what}\nTILT=NONE\n1 -1 1 {len(V)} {len(H)} 1 2 0 0 0\n1 1 {w}\n' + ' '.join(f'{x:g}' for x in V) + '\n' + ' '.join(f'{x:g}' for x in H) + '\n')
        for j in range(len(H)): f.write(' '.join(f'{c:.1f}' for c in t[:, j]) + '\n')
    J['types'][k] = dict(what=what, lumens=lm, kelvin=cct, watts=w, peak=round(float(t.max()), 1), candela=[[round(float(c), 1) for c in r] for r in t]); print(k, lm, 'lm, table holds', round(lumens(t)), 'peak', round(float(t.max())))
json.dump(J, open(os.path.join(PROJECT, 'Config', 'photometrics.json'), 'w'), separators=(',', ':'))
