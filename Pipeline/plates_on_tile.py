"""Puts the cover plates of outlets and switches on the face of the backsplash tile. finishout.py does this at its end; for an
existing file run it on JobData/data/elements.json:  py -3.12 plates_on_tile.py <elements.json>

mep.py sets every plate on the gypsum, and the tile comes out from there by a depth that differs from wall to wall. A plate over a
tile keeps its place along the wall, its height and the way it faces; only its back moves to the face of the tile, and it gets the
thickness of every other plate. The plates go on after the tile in the schedule, so there is no stage with a plate standing off a
bare wall. Running it again changes nothing."""
import json, math, sys
import numpy as np

T = .008      # a plate, m
PLATES = ('dev_duplex', 'dev_gfci', 'dev_toggle')


def turn(deg): a = math.radians(deg or 0); return np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]])


def apply(E):
    """Returns the ids of the plates it moved."""
    tiles = {}
    for e in E:
        if e['category'] == 'backsplash': tiles.setdefault((e['building'], e['level']), []).append((turn(e['rot_y']), np.array(e['center']), np.array(e['size']) / 2))
    moved = []
    for e in E:
        if e.get('fixture') not in PLATES: continue
        n = turn(e['rot_y'])[:, 2]; c = np.array(e['center'], float); w, tall, t = e['size']
        for R, tc, h in tiles.get((e['building'], e['level']), []):
            k = 0 if h[0] < h[2] else 2; q = R.T @ (c - tc); f = R.T @ n      # k: the tile's thin side
            if abs(f[k]) < .9 or abs(q[2 - k]) > h[2 - k] + w / 2 or abs(q[1]) > h[1] + tall / 2 or abs(q[k]) > .10: continue
            if (abs(q[2 - k]) > h[2 - k] - w / 2 or abs(q[1]) > h[1] - tall / 2): print('half on the tile:', e['id'])
            out = h[k] - q[k] * np.sign(f[k])      # from the plate's middle to the face of the tile
            to = [round(float(v), 4) for v in c + n * (out + T / 2)]
            if t != T or max(abs(a - b) for a, b in zip(to, e['center'])) > .0002: e['center'] = to; e['size'] = [w, tall, T]; moved.append(e['id'])
            break
    return moved


if __name__ == '__main__':
    with open(sys.argv[1], encoding='utf-8') as f: d = json.load(f)
    m = apply(d['elements'])
    if m:
        with open(sys.argv[1], 'w', encoding='utf-8') as f: json.dump(d, f)
    print('plates moved onto the tile:', len(m))
