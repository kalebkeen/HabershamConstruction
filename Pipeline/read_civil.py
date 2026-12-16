"""Reads the civil DXF (converted from the DWG with ODA File Converter) into flat world-space lines.

    py -3.12 read_civil.py <civil.dxf> <out.pkl>
Every entity is taken out of its blocks, so each result is (layer, kind, points, extra) in the drawing's
own coordinates: South Carolina state plane feet, x east, y north.
"""
import math
import pickle
import sys

SKIP = {'ACAD_PROXY_ENTITY', 'VIEWPORT', '3DSOLID', 'ATTDEF', 'ENDBLK', 'BLOCK', 'SEQEND'}


def load(path):
    L = open(path, encoding='utf8', errors='replace').read().split('\n')
    blocks, model, sec, blk, cur = {}, [], None, None, None
    pairs = [(int(L[k]), L[k + 1].strip()) for k in range(0, len(L) - 1, 2)]
    def flush():
        if cur is not None and sec in ('BLOCKS', 'ENTITIES'):
            (model if blk is None else blocks.setdefault(blk, [])).append(cur)
    for k, (c, v) in enumerate(pairs):
        if c != 0:
            if cur is not None:
                cur[1].append((c, v))
            continue
        flush()
        cur = None
        if v == 'SECTION':
            sec, blk = pairs[k + 1][1], None
        elif v == 'ENDSEC':
            sec = None
        elif sec == 'BLOCKS' and v == 'BLOCK':
            blk = next(b for a, b in pairs[k + 1:k + 40] if a == 2)
            cur = ('BLOCK', [])
        elif sec in ('BLOCKS', 'ENTITIES'):
            cur = (v, [])
    return blocks, model


def get(e, code, default=None):
    return next((v for c, v in e[1] if c == code), default)


def num(e, code, default=0.0):
    return float(get(e, code, default))


def arc(cx, cy, r, a0, a1, step=0.15):
    if a1 <= a0:
        a1 += 2 * math.pi
    n = max(2, int((a1 - a0) / step) + 1)
    return [(cx + r * math.cos(a0 + (a1 - a0) * i / n), cy + r * math.sin(a0 + (a1 - a0) * i / n)) for i in range(n + 1)]


def bulge(p, q, b):
    """Points after p up to q for a polyline segment with this bulge."""
    if abs(b) < 1e-6 or p == q:
        return [q]
    th = 4 * math.atan(b)
    d = math.dist(p, q)
    r = d / (2 * math.sin(th / 2))
    mx, my = (p[0] + q[0]) / 2, (p[1] + q[1]) / 2
    h = r * math.cos(th / 2)
    cx, cy = mx - h * (q[1] - p[1]) / d, my + h * (q[0] - p[0]) / d
    a0 = math.atan2(p[1] - cy, p[0] - cx)
    n = max(2, int(abs(th) / 0.15) + 1)
    return [(cx + abs(r) * math.cos(a0 + th * i / n), cy + abs(r) * math.sin(a0 + th * i / n)) for i in range(1, n)] + [q]


def poly(verts, closed):
    out = [verts[0][:2]]
    ring = verts + [verts[0]] if closed else verts
    for a, b in zip(ring, ring[1:]):
        out += bulge(a[:2], b[:2], a[2])
    return out


def lwverts(codes):
    v = []
    for c, x in codes:
        if c == 10:
            v.append([float(x), 0.0, 0.0])
        elif c == 20 and v:
            v[-1][1] = float(x)
        elif c == 42 and v:
            v[-1][2] = float(x)
    return [tuple(p) for p in v]


def hatch(e):
    """Boundary loops of a hatch (polyline loops, and loops of lines and arcs)."""
    codes, loops, i = e[1], [], 0
    while i < len(codes) and codes[i][0] != 91:
        i += 1
    while i < len(codes) and codes[i][0] != 75:
        if codes[i][0] != 92:
            i += 1
            continue
        flag = int(codes[i][1])
        i += 1
        if flag & 2:
            body, closed = [], True
            while i < len(codes) and codes[i][0] in (72, 73, 93, 10, 20, 42):
                body.append(codes[i])
                i += 1
            v = lwverts(body)
            if len(v) > 2:
                loops.append(poly(v, closed))
        else:
            pts, n = [], 0
            if codes[i][0] == 93:
                n = int(codes[i][1])
                i += 1
            for _ in range(n):
                if codes[i][0] != 72:
                    break
                t, d, j = int(codes[i][1]), {}, i + 1
                while j < len(codes) and codes[j][0] not in (72, 97, 92, 75):
                    d.setdefault(codes[j][0], float(codes[j][1]) if codes[j][0] < 100 else 0)
                    j += 1
                i = j
                if t == 1:
                    seg = [(d[10], d[20]), (d[11], d[21])]
                elif t == 2:
                    a0, a1 = math.radians(d[50]), math.radians(d[51])
                    if d.get(73, 1):
                        seg = arc(d[10], d[20], d[40], a0, a1)
                    else:
                        seg = [(x, 2 * d[20] - y) for x, y in arc(d[10], d[20], d[40], a0, a1)]
                else:
                    continue
                pts += seg
            if len(pts) > 2:
                loops.append(pts)
    return loops


def own(e):
    t = e[0]
    if t == 'LINE':
        return [('line', [(num(e, 10), num(e, 20)), (num(e, 11), num(e, 21))], num(e, 30))]
    if t == 'LWPOLYLINE':
        v = lwverts(e[1])
        closed = bool(int(get(e, 70, 0)) & 1)
        return [('closed' if closed else 'line', poly(v, closed), num(e, 38))] if len(v) > 1 else []
    if t == 'ARC':
        return [('line', arc(num(e, 10), num(e, 20), num(e, 40), math.radians(num(e, 50)), math.radians(num(e, 51))), None)]
    if t == 'CIRCLE':
        return [('closed', arc(num(e, 10), num(e, 20), num(e, 40), 0, 2 * math.pi, 0.4), None)]
    if t == 'HATCH':
        return [('hatch', h, get(e, 2)) for h in hatch(e)]
    if t in ('TEXT', 'MTEXT', 'ATTRIB'):
        s = ''.join(v for c, v in e[1] if c == 3) + (get(e, 1) or '')
        return [('text', [(num(e, 10), num(e, 20))], s)]
    if t == 'POLYLINE':
        return []
    return []


def flatten(blocks, model):
    out = []

    def walk(ents, m, layer, path, depth):
        base = (0.0, 0.0)
        for e in ents:
            if e[0] == 'BLOCK':
                base = (num(e, 10), num(e, 20))
        a, b, c, d, tx, ty = m
        def w(p):
            x, y = p[0] - base[0], p[1] - base[1]
            return (a * x + c * y + tx, b * x + d * y + ty)
        poly3 = None
        for e in ents:
            if any(x == (67, '1') for x in e[1][:12]):
                continue  # paper space
            lay = get(e, 8, '0')
            lay = layer if lay == '0' and layer else lay
            if e[0] == 'POLYLINE':
                poly3 = [lay, int(get(e, 70, 0)), []]
            elif e[0] == 'VERTEX' and poly3:
                poly3[2].append((num(e, 10), num(e, 20), num(e, 42)))
            elif e[0] == 'SEQEND' and poly3:
                if len(poly3[2]) > 1:
                    cl = bool(poly3[1] & 1)
                    out.append((poly3[0], 'closed' if cl else 'line', [w(p) for p in poly(poly3[2], cl)], None, path))
                poly3 = None
            elif e[0] == 'INSERT':
                n = get(e, 2)
                if n not in blocks or depth > 8:
                    continue
                x, y = w((num(e, 10) + base[0] * 0, num(e, 20)))
                r, sx, sy = math.radians(num(e, 50)), num(e, 41, 1), num(e, 42, 1)
                mir = -1.0 if num(e, 230, 1) < 0 else 1.0   # extrusion (0,0,-1): x is mirrored
                if mir < 0:
                    x, y = w((-num(e, 10), num(e, 20)))
                ca, sa = math.cos(r), math.sin(r)
                la, lb, lc, ld = mir * ca * sx, sa * sx, -mir * sa * sy, ca * sy
                mm = (a * la + c * lb, b * la + d * lb, a * lc + c * ld, b * lc + d * ld, x, y)
                out.append((lay, 'insert', [(x, y)], (n, math.degrees(math.atan2(mm[1], mm[0])), math.hypot(mm[0], mm[1])), path))
                walk(blocks[n], mm, lay, path + (n,), depth + 1)
            elif e[0] not in SKIP:
                flip = num(e, 230, 1) < 0
                for kind, pts, extra in own(e):
                    if flip and e[0] in ('LWPOLYLINE', 'ARC', 'CIRCLE'):
                        pts = [(-p[0], p[1]) for p in pts]
                    out.append((lay, kind, [w(p) for p in pts], extra, path))
    walk(model, (1.0, 0.0, 0.0, 1.0, 0.0, 0.0), None, (), 0)
    return out


if __name__ == '__main__':
    flat = flatten(*load(sys.argv[1]))
    pickle.dump(flat, open(sys.argv[2], 'wb'))
    print(len(flat), 'pieces')
