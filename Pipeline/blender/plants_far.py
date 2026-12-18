"""Far versions of the plant models: JobData/assets/fixtures/plant_*_v2_far.glb, about a sixth of the triangles.
The simulator draws them for a plant that is small on screen (HabershamGlb::Load picks up "<model>_far.glb" as LOD 1).
Run after plants.py:  blender -b -P Pipeline\\blender\\plants_far.py      (or python with the bpy module)
The far model keeps every branch and a share of the leaves, each leaf drawn larger.
"""
import glob, json, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lib

FIX = lib.GLB
KEEP = {'plant_TRAA': .3}      # share of the leaves kept; the groundcover is small already


def read(path):
    b = open(path, 'rb').read(); jl = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + jl]); bn = b[20 + jl + 8:]
    pr = j['meshes'][0]['primitives'][0]; A = j['accessors']; V = j['bufferViews']
    def acc(i):
        a = A[i]; v = V[a['bufferView']]; n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        dt = {5126: '<f4', 5125: '<u4', 5123: '<u2', 5121: 'u1'}[a['componentType']]
        x = np.frombuffer(bn, dt, a['count'] * n, v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, n).astype(float)
        if a.get('normalized'): x /= {5123: 65535, 5121: 255}[a['componentType']]
        return x
    at = pr['attributes']
    return acc(at['POSITION']), acc(at['COLOR_0']), acc(at['TEXCOORD_0']), acc(pr['indices']).ravel().astype(int)


def far(src, keep):
    """All the bark (vertex alpha 0); a share of the leaves and flowers (one triangle each), each grown about its middle
    so the crown keeps its fullness from a distance."""
    P, C, U, I = read(src); T = I.reshape(-1, 3)
    leaf = C[T[:, 0], 3] > .05; rng = np.random.default_rng(1)
    pick = ~leaf | (rng.random(len(T)) < keep)
    T = T[pick]; grow = np.where(leaf[pick], 1 / np.sqrt(keep), 1.0)
    co = P[T]; mid = co.mean(1, keepdims=True); co = mid + (co - mid) * grow[:, None, None]
    e1, e2 = co[:, 1] - co[:, 0], co[:, 2] - co[:, 0]; n = np.cross(e1, e2); n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    nr = np.repeat(n, 3, 0); co = co.reshape(-1, 3); col = C[T].reshape(-1, 4); rm = U[T].reshape(-1, 2)
    out = src[:-4] + '_far.glb'; tris, _ = lib.write_glb(out, co, nr, col, rm)
    print(f'FAR {os.path.basename(out)}: {len(I) // 3} -> {tris} triangles')
    return tris


if __name__ == '__main__':
    for f in sorted(glob.glob(os.path.join(FIX, 'plant_*_v2.glb'))):
        k = os.path.basename(f)[:-7]
        far(f, KEEP.get(k, .15))
