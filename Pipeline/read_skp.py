"""Read the architect's SketchUp models into named parts with real geometry.

Usage: py -3.12 -I read_skp.py <skppy folder> <model folder> <out folder>
Writes <model>.pkl per file: {'materials': {name: (r,g,b,a)}, 'parts': [
  {'group': 'First Floor', 'name': 'ExtWall_0_FirstFloor', 'layer': str, 'tris': {material: (n,3,3) float array}}]}
Coordinates are meters in the model's own frame, z up.
"""
import glob, os, pickle, sys
sys.path.insert(0, sys.argv[1])
import numpy as np
import skppy
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from geom import face_tris

IN = 0.0254

def matrix(t):
    m = np.eye(4)
    if t is None: return m
    t = list(t)
    s = t[12] if len(t) > 12 and t[12] else 1.0
    m[:3, 0], m[:3, 1], m[:3, 2], m[:3, 3] = t[0:3], t[3:6], t[6:9], t[9:12]
    m[:3, :3] /= s
    return m

def read(path):
    m = skppy.load(path)
    D = {d.id: d for d in m.definitions}
    L = {l.id: l.name for l in m.layers}
    M = {x.id: x for x in m.materials}
    cache = {}
    def mesh(ents, key):
        if key in cache: return cache[key]
        V = {v.id: (v.position.x, v.position.y, v.position.z) if hasattr(v, 'position') else (v.x, v.y, v.z) for v in ents.vertices}
        out = {}
        E = {e.id: e for e in ents.edges}
        def loop(l):
            r = []
            for eu in l.edge_uses:
                e = E[eu.edge_id]; r.append(V[e.end_vertex_id if eu.reversed else e.start_vertex_id])
            return r
        for f in ents.faces:
            mid = f.front_material_id or f.back_material_id
            t = face_tris(loop(f.outer_loop), [loop(h) for h in f.inner_loops], f.plane[:3])
            if len(t): out.setdefault(mid, []).append(t)
        cache[key] = {k: np.concatenate(v) for k, v in out.items()}
        return cache[key]
    def walk(defn, xf, mat, out):
        for mid, tris in mesh(defn.entities, defn.id).items():
            name = M[mid or mat].name if (mid or mat) in M else 'Default'
            w = tris.reshape(-1, 3) @ xf[:3, :3].T + xf[:3, 3]
            w = w.reshape(-1, 3, 3)
            if np.linalg.det(xf[:3, :3]) < 0: w = w[:, ::-1]
            out.setdefault(name, []).append(w * IN)
        for i in list(defn.entities.groups) + list(defn.entities.component_instances):
            walk(D[i.definition_id], xf @ matrix(i.transform), i.material_id or mat, out)
    parts = []
    for r in m.entities.groups:
        rx = matrix(r.transform); rd = D[r.definition_id]
        for g in list(rd.entities.groups) + list(rd.entities.component_instances):
            gx = rx @ matrix(g.transform); gd = D[g.definition_id]
            kids = list(gd.entities.groups) + list(gd.entities.component_instances)
            for i in kids:
                out = {}
                walk(D[i.definition_id], gx @ matrix(i.transform), i.material_id, out)
                if out:
                    parts.append({'group': g.name, 'name': i.name or D[i.definition_id].name, 'layer': L.get(i.layer_id, ''),
                                  'tris': {k: np.concatenate(v) for k, v in out.items()}})
            if len(gd.entities.faces): print('loose faces in', g.name, len(gd.entities.faces))
    return {'materials': {x.name: (x.color.r, x.color.g, x.color.b, round(255 * (x.alpha or 0))) for x in m.materials if x.color}, 'parts': parts}

if __name__ == '__main__':
    os.makedirs(sys.argv[3], exist_ok=True)
    for f in sorted(glob.glob(os.path.join(sys.argv[2], '*.skp'))):
        d = read(f)
        n = os.path.splitext(os.path.basename(f))[0]
        pickle.dump(d, open(os.path.join(sys.argv[3], n + '.pkl'), 'wb'))
        allp = np.concatenate([t.reshape(-1, 3) for p in d['parts'] if p['group'] not in ('Site',) for t in p['tris'].values()])
        print(n, len(d['parts']), 'parts', sum(len(t) for p in d['parts'] for t in p['tris'].values()), 'triangles', allp.min(0).round(2), allp.max(0).round(2))
        print(d['materials'])
