"""Colors (finish_colors.py) applied to the door and cabinet models."""
import json, os, struct
import numpy as np
from finish_colors import *

def rgb(h): return tuple(int(h[i:i + 2], 16) / 255 for i in (1, 3, 5))

def recolor(src, dst, f):
    """Copies a .glb with f(positions, colors) applied to its vertex colors."""
    b = bytearray(open(src, 'rb').read()); n = struct.unpack('<I', b[12:16])[0]; j = json.loads(bytes(b[20:20 + n])); base = 28 + n
    for m in j['meshes']:
        for q in m['primitives']:
            def arr(name):
                a = j['accessors'][q['attributes'][name]]; v = j['bufferViews'][a['bufferView']]; k = {'VEC3': 3, 'VEC4': 4}[a['type']]
                return np.frombuffer(b, {5126: '<f4', 5123: '<u2'}[a['componentType']], a['count'] * k, base + v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, k)
            c = arr('COLOR_0'); c[:, :3] = np.round(np.clip(f(arr('POSITION'), c[:, :3] / 65535), 0, 1) * 65535)
    open(dst, 'wb').write(b)

def models(folder):
    """Entry doors in each building's color outside and Alabaster inside; satin nickel pulls on the cabinets."""
    g = lambda n: os.path.join(folder, n)
    for b, col in DOORS.items():
        for side, sg in (('a', 1), ('b', -1)):
            def f(p, c):
                wood = c[:, 0] > c[:, 2] * 1.5; c = c.copy(); out = p[:, 2] * sg > 0; shade = np.where(c[:, 0] < .37, 1, .93)[:, None]      # the recessed panels a little darker
                return np.where(wood[:, None], np.where(out[:, None], rgb(col), rgb(ALABASTER)) * shade, c)
            recolor(g('entry_door.glb'), g(f'entry_door__b{b}{side}.glb'), f)
    for n in ('cabinet_base_v2.glb', 'cabinet_upper_v2.glb'):
        recolor(g(n), g(n), lambda p, c: np.where((c[:, :1] < .3), (.72, .71, .69), c))
