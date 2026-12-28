"""Gives every patio door its working leaf as a record of its own, so the viewer can open it. Run on JobData/data/elements.json
after blender/windows.py (which makes the models and patio_leaf_boxes.json):  py -3.12 patio_leaves.py <elements.json>

The door's own record keeps the frame and the fixed leaf. The leaf's record names it in "leaf_of", is drawn closed, has its local x
from the hinge to the free edge and turns "swing_deg" to stand open outside (GameModeDoors.cpp). It is built and finished with the
door. Which leaf works: patio_doors.csv, from the floor plans. Running it again replaces what it added; the leaves go last, so no
other record changes its place."""
import csv, json, math, os, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__)); IN = .0254


def turn(deg): a = math.radians(deg); return np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]])


def apply(E):
    side = {r['unit']: r['working_leaf'] for r in csv.DictReader(open(os.path.join(HERE, 'patio_doors.csv')))}
    boxes = json.load(open(os.path.join(HERE, 'patio_leaf_boxes.json'))); E[:] = [e for e in E if not e.get('leaf_of')]; new = []
    for e in E:
        if e['category'] != 'patio_doors': continue
        f = e['fixture'].split('__')[0]; hand = side[e['unit']]; b = boxes[f][hand]; o = b['out']
        # model inches (x along, y up, z out) to the record's axes, as lib2.frame_of; a record a little longer stretches its model
        F = np.array([[o, 0, 0], [0, 1, 0], [0, 0, o]] if b['thin'] == 'z' else [[0, 0, o], [0, 1, 0], [-o, 0, 0]], float)
        k = np.array(e['size']) / np.array(b['size']); T = turn(e['rot_y'])
        c = np.array(e['center']) + T @ (k * (F @ np.array(b['center']) * IN)); size = np.abs(F.T @ k) * np.array(b['box']) * IN
        x = T @ F @ np.array([-1. if hand == 'right' else 1., 0, 0])      # from the hinge to the free edge
        r = {q: v for q, v in e.items() if q not in ('fixture', 'swing_deg')}
        r.update(id=e['id'] + '.leaf', leaf_of=e['id'], center=[round(float(v), 4) for v in c], size=[round(float(v), 4) for v in size],
                 rot_y=round(math.degrees(math.atan2(-x[2], x[0])), 3), fixture=f'{f}__leaf{hand[0]}', swing_deg=90 if hand == 'right' else -90, links=[dict(q) for q in e['links']], tags=list(e['tags']))
        e['fixture'] = f'{f}__open{hand[0]}'; new.append(r)
    E.extend(new); return len(new)


if __name__ == '__main__':
    p = sys.argv[1]; J = json.load(open(p)); n = apply(J['elements']); json.dump(J, open(p, 'w')); print(n, 'patio door leaves')
