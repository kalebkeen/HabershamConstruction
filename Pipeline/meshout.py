"""Writes part geometry as small .glb models the viewer draws in a unit box (see GlbMeshes.cpp)."""
import hashlib, json, os, struct
import numpy as np

class MeshStore:
    """Deduplicates parts by shape: equal parts share one model file."""
    def __init__(s, folder):
        s.folder = folder; s.seen = {}; s.tris = 0
        os.makedirs(folder, exist_ok=True)
        for f in os.listdir(folder):
            if f[:3] in ('hg-', 'hm-', 'hf-') and f.endswith('.glb') and not f.endswith('_v2.glb'): os.remove(os.path.join(folder, f))      # fine-detail models (Pipeline/blender) stay

    def add(s, kind, groups, uniform=False, salt=''):
        """kind: 'hg' has glass, 'hm' matte, 'hf' fixture. groups: [(tris (n,3,3) model frame z up, (r,g,b,a) 0-1)].
        salt: keeps equal shapes apart whose fine-detail models differ (a window's divided lites).
        Returns (name, center, size) with center and size in the model frame (x, y, z up)."""
        T = np.concatenate([g[0] for g in groups])
        C = np.concatenate([np.repeat(np.array(g[1], float)[None], len(g[0]), 0) for g in groups])
        e1, e2 = T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]; n = np.cross(e1, e2); L = np.linalg.norm(n, axis=1)
        ok = L > 1e-9; T, C, n = T[ok], C[ok], n[ok] / L[ok][:, None]
        mn, mx = T.reshape(-1, 3).min(0), T.reshape(-1, 3).max(0)
        size = np.maximum(mx - mn, 1e-3)
        if uniform: size = np.full(3, size.max())      # wide, flat ground surfaces: squashing them to a cube ruins their normals
        cen = (mn + mx) / 2
        U = (T - cen) / size; N = n * size; N /= np.linalg.norm(N, axis=1)[:, None]
        pos = np.stack([U[..., 0], U[..., 2], -U[..., 1]], -1).reshape(-1, 3).astype('<f4')
        nrm = np.repeat(np.stack([N[:, 0], N[:, 2], -N[:, 1]], -1), 3, 0).astype('<f4')
        col = np.repeat(C, 3, 0).astype('<f4')
        h = hashlib.sha1(kind.encode() + salt.encode() + np.round(pos, 3).tobytes() + np.round(col, 2).tobytes() + np.round(size, 2).tobytes()).hexdigest()[:12]
        name = f'{kind}-{h}'
        if name not in s.seen:
            s.seen[name] = len(T); s.tris += len(T)
            b = pos.tobytes() + nrm.tobytes() + col.tobytes(); n_ = len(pos)
            j = {'asset': {'version': '2.0'}, 'buffers': [{'byteLength': len(b)}],
                 'bufferViews': [{'buffer': 0, 'byteOffset': 0, 'byteLength': n_ * 12}, {'buffer': 0, 'byteOffset': n_ * 12, 'byteLength': n_ * 12}, {'buffer': 0, 'byteOffset': n_ * 24, 'byteLength': n_ * 16}],
                 'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': n_, 'type': 'VEC3', 'min': pos.min(0).tolist(), 'max': pos.max(0).tolist()},
                               {'bufferView': 1, 'componentType': 5126, 'count': n_, 'type': 'VEC3'}, {'bufferView': 2, 'componentType': 5126, 'count': n_, 'type': 'VEC4'}],
                 'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'NORMAL': 1, 'COLOR_0': 2}}]}], 'nodes': [{'mesh': 0}], 'scenes': [{'nodes': [0]}], 'scene': 0}
            js = json.dumps(j, separators=(',', ':')).encode(); js += b' ' * (-len(js) % 4); b += b'\0' * (-len(b) % 4)
            with open(os.path.join(s.folder, name + '.glb'), 'wb') as f:
                f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(b)) + struct.pack('<I4s', len(js), b'JSON') + js + struct.pack('<I4s', len(b), b'BIN\0') + b)
        return name, cen, size

def box_tris(x0, y0, z0, x1, y1, z1):
    v = np.array([[x, y, z] for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)], float)
    q = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return v[np.array([t for a, b, c, d in q for t in ((a, b, c), (a, c, d))])]

def beam_tris(p, q, w, t, up=(0, 0, 1)):
    """A straight member from p to q: w deep along up, t wide across."""
    p, q = np.asarray(p, float), np.asarray(q, float); d = q - p; L = np.linalg.norm(d); d /= L
    s = np.cross(up, d)
    if np.linalg.norm(s) < 1e-6: s = np.cross((1, 0, 0), d)
    s /= np.linalg.norm(s); u = np.cross(d, s)
    B = box_tris(0, -t / 2, -w / 2, L, t / 2, w / 2)
    return p + B[..., 0:1] * d + B[..., 1:2] * s + B[..., 2:3] * u

def components(T, tol=3):
    """Splits a triangle soup into connected pieces."""
    key = {}; V = np.round(T.reshape(-1, 3), tol); ids = np.array([key.setdefault(tuple(v), len(key)) for v in V]).reshape(-1, 3)
    par = list(range(len(key)))
    def f(a):
        while par[a] != a: par[a] = par[par[a]]; a = par[a]
        return a
    for a, b, c in ids: par[f(a)] = f(b); par[f(b)] = f(c)
    r = np.array([f(a) for a in ids[:, 0]])
    return [T[r == k] for k in np.unique(r)]
