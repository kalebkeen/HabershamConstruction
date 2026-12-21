"""Places the nine buildings, the structures and the site, and writes elements.json (no links yet).

Run: py -3.12 build_model.py <out elements.json> <fixtures folder>
Reads out/skp/*.pkl (read_skp.py), out/doors.json (read_doors.py), out/civil_flat.pkl (read_civil.py).
"""
import collections, glob, json, math, pickle, sys
import numpy as np
import arch, casework, mep, site_mep, structures, finishes, window_schedule, maintenance_closet, sprinklers
from arch import Builder, COL, groups_of
from meshout import MeshStore, box_tris, beam_tris
from ground import *

MODEL = {'7': 'Building_7', '8': '8_11', '11': '8_11', '9': '9_10', '10': '9_10', '12': '12-13', '13': '12-13', '14': '14-15', '15': '14-15'}
INTERIOR = {'drywall', 'hat_channel', 'carpet', 'floor_finish', 'interior_doors', 'ext_unit_doors', 'patio_doors', 'windows', 'door_frames', 'wall_insulation',
            'cabinets', 'countertops', 'backsplash', 'appliances', 'plumbing_fixtures', 'toilets', 'tubs_showers', 'water_heaters', 'mirrors', 'electrical_devices', 'electrical_trim', 'electrical_rough', 'fire_alarm_devices',
            'fire_alarm_rough', 'hvac_rough', 'hvac_equipment', 'plumbing_rough', 'sprinkler_heads', 'sprinkler_piping'}
R, ids = [], {}
store = MeshStore(sys.argv[2]); doors = json.load(open(HERE + '/out/doors.json')); apartments = []


def put(e, bld, org, th, z0, unit=None):
    """Moves one local record to the site."""
    c, s = math.cos(th), math.sin(th); x, y, z = e['c']; E, N = org[0] + x * c - y * s, org[1] + x * s + y * c
    k = (bld, e['level'], e['category']); n = ids[k] = ids.get(k, -1) + 1
    r = dict(id=f'{bld}.{e["level"]}.{e["category"]}.{n:04d}', building=bld, level=e['level'], category=e['category'], discipline='site' if bld == 'SITE' else 'building',
             shape=e['shape'], center=[round(float(E), 4), round(float(z + z0), 4), round(float(-N), 4)], size=[round(float(max(v, .001)), 4) for v in e['size']],
             rot_y=round(e.get('rot', 0) + math.degrees(th), 3), host_id=None, source='plans', trust=e.get('trust', 'plans'), tags=e.get('tags', []))
    for f in ('fixture', 'color', 'paint_color', 'temporary', 'existing', 'plant', 'on', 'light', 'swing_deg', 'lites'):
        if e.get(f): r[f] = e[f]
    if 'solid' in e: r['solid'] = [round(max(v, .001), 4) for v in e['solid']]
    if unit: r['unit'] = unit
    R.append(r); return r


def model(tag, _c={}):
    if tag not in _c: _c[tag] = pickle.load(open([f for f in glob.glob(HERE + '/out/skp/*.pkl') if tag in f][0], 'rb'))
    return _c[tag]


def unit_of(b, lv, x, y, L): return f'{b}{lv}{({(0, 1): 3, (0, 0): 4, (1, 1): 1, (1, 0): 2})[(int(x > L / 2), int(y > 7.52))]}'


def standard_13(d, dj):
    """The architect's file for buildings 9 to 15 repeats building 8, accessible apartment x13 included. Their sheets (general notes: "1 bedroom,
    type B") and floor plans draw x13 as a standard apartment, so its walls and doorways are taken from x11, its mirror image."""
    W = max(arch.bb(p)[1][0] for p in d['parts'] if p['group'] == 'First Floor' and p['name'].startswith('ExtWall'))
    q = lambda p: p['group'] == 'First Floor' and p['name'].startswith('IntWall') and arch.bb(p)[0][1] > 7.5
    keep = [p for p in d['parts'] if not (q(p) and arch.bb(p)[1][0] < W / 2)]
    twin = [dict(p, name=p['name'].replace('_FirstFloor', 'm_FirstFloor'), tris={m: (np.asarray(t, float) * [-1, 1, 1] + [W, 0, 0])[:, ::-1] for m, t in p['tris'].items()}) for p in d['parts'] if q(p) and arch.bb(p)[0][0] > W / 2]
    D, N = dj[1], []
    for o in D:
        c = (o['a0'], o['b0']) if o['axis'] == 0 else (o['b0'], o['a0']); inner = 7.5 < c[1] < 14.8 and not o['model']
        if inner and c[0] < W / 2 - 1.4: continue
        N.append(o)
        if inner and c[0] > W / 2 + 1.4:
            m = dict(o); k = 'a' if o['axis'] == 0 else 'b'; m[k + '0'], m[k + '1'] = W - o[k + '1'], W - o[k + '0']
            if o['swing']: h, sd, n = o['swing']; m['swing'] = [1 - h, sd, n] if o['axis'] == 0 else [h, 1 - sd, n]
            N.append(m)
    return dict(d, parts=keep + twin), {**dj, 1: N}


# --- buildings ------------------------------------------------------------------------------------
for b in FFE:
    org, th, L, _ = PLACE[b]; z = (FFE[b] - DATUM) * F; d = model(MODEL[b]); dj = {l: doors[f'{b}.L{l}']['doors'] for l in (1, 2, 3)}
    for q in dj[1]:      # a swing left unread on the first floor plan comes from the same doorway one floor up
        if not q['swing']:
            for o in dj[2] + dj[3]:
                if o['swing'] and o['axis'] == q['axis'] and abs(o['a0'] - q['a0']) < .08 and abs(o['b0'] - q['b0']) < .08: q['swing'] = o['swing']; break
    if b not in ('7', '8'): d, dj = standard_13(d, dj)
    d = dict(window_schedule.apply(d, b), bld=b)
    grey = COL['Door']; COL['Door'] = (*finishes.rgb(finishes.DOORS[b]), 1); E, i = arch.build(d, dj, store); COL['Door'] = grey; W = i['width']
    finishes.models(sys.argv[2]) if b == '7' else None
    for e in E:
        if e['category'] == 'ext_unit_doors': e['fixture'] = f"entry_door__b{b}{e['face']}"
    s = Builder(store); s.e = E
    casework.build(s, i['levels'], W, i['depth'], i['two_bed'], ('713', '813'), lambda lv, x, y: unit_of(b, lv, x, y, W))
    shingles = np.concatenate([np.asarray(p['tris']['Roof_Shingle'], float) for p in d['parts'] if 'Roof_Shingle' in p['tris'] and p['group'] != 'Appendage'])
    missed = mep.build(s, i['levels'], W, i['depth'], i['two_bed'], ('713', '813'), lambda lv, x, y: unit_of(b, lv, x, y, W), shingles, list(E))
    fdc = next(((lx, i['depth'] if ly > i['depth'] / 2 else 0) for p, r in ins('fdc') for _, lx, ly, k in [nearest(p)] if k == b), None)
    sprinklers.build(s, i['levels'], W, i['depth'], i['two_bed'], list(E), fdc); print(b, 'sprinkler heads', sum(e['category'] == 'sprinkler_heads' for e in s.e), 'fdc', fdc)
    mtr = [p for p, r in ins('ELECMTR Apartments') if nearest(p)[3] == b]; east = bool(mtr) and nearest(mtr[0])[1] > W / 2
    mep.feeders(s, W, i['depth'], i['two_bed'], W + .25 if east else -.25, i['levels'])
    if missed: print(b, 'no wall found for', len(missed), collections.Counter(missed).most_common(12))

    def part(p, flip):
        g = groups_of(p); return [((t * [-1, 1, 1] + [W, 0, 0])[:, ::-1], c) for t, c in g] if flip else g
    if b in ('7', '8', '12', '13', '14', '15'):      # fenced condenser yard: east side on 13 and 15
        fence = [p for p in model('12-13')['parts'] if p['name'] == 'WestFence'][0]; s.mesh('EX', 'yard_fence', 'hm', part(fence, b in ('13', '15')), trust='model')
    extra = []
    if b in SIDE:
        fl = SIDE[b] < 0; mk = {'14': 'M14', '15': 'M15'}.get(b); t = Builder(store); app = {p['name']: p for p in d['parts'] if p['group'] == 'Appendage'}
        g = lambda n: part(app[n], fl)
        if mk == 'M14': g = lambda n, g=g: maintenance_closet.clear(n, g(n), W)
        if mk is None:
            for n in ('Columns', 'Beams', 'Screens', 'LowWall', 'Ceiling', 'Gates'): t.mesh('EX', 'attached_structure', 'hm', g(n), trust='model')
            t.mesh('EX', 'roofing', 'hm', g('Roof'), trust='model')
        else:
            x0, x1 = (-7.31, 0) if fl else (W, W + 7.31)
            t.box('EX', 'struct_footing', x0, 7.63, -.6, x1, 14.34, -.3, trust='assumed'); t.box('EX', 'struct_slab', x0, 7.63, -.102, x1, 14.34, 0, trust='model')
            t.mesh('EX', 'pavilion_structure', 'hm', [(q, (.80, .66, .44, 1)) for q, _ in g('Walls')], trust='model'); m = np.array([(x0 + x1) / 2, 10.985, 0])
            t.mesh('EX', 'struct_trim', 'hm', [((q - m) * [1.004, 1.004, 1] + m, (1, 1, 1, 1)) for q, _ in g('Walls')], trust='model')
            for n, c in (('Roof', 'struct_roof'), ('Trim', 'struct_trim'), ('Battens', 'struct_trim'), ('ServiceCourt', 'struct_trim'), ('Trellis', 'struct_trim'), ('Partitions', 'drywall'), ('Fixtures', 'struct_plumbing')):
                t.mesh('EX', c, 'hm', g(n), trust='model')
            for mat, c in (('GarageDoor', 'garage_doors'), ('Door', 'struct_doors')):
                t.mesh('EX', c, 'hf', [(q, COL[mat]) for q, k in part(dict(tris={mat: app['Doors']['tris'][mat]}), fl)], trust='model')
            if mk == 'M14': maintenance_closet.build(t, W)
        extra = [(e, mk or b) for e in t.e]
    for name, g0, g1 in i['eaves']:      # a downspout at each end of the main eaves, against the wall
        g0, g1 = np.array(g0), np.array(g1); n_ = np.linalg.norm(g1 - g0); u = (g1 - g0) / n_; nrm = np.array([-u[1], u[0], 0])
        if name.startswith('BalconyShed') or n_ < 4: continue
        for p, q in ((g0, u), (g1, -u)):
            def clash(o):      # distance to the nearest window or patio door in this wall, along the wall
                m_ = p + q * o + nrm * .55
                return min([abs(float((np.array(w['c'])[:2] - m_[:2]) @ q[:2])) - abs(float(np.array(w['size'])[:2] @ np.abs(q[:2]))) / 2 for w in E if w['category'] == 'windows' and abs(float((np.array(w['c'])[:2] - m_[:2]) @ nrm[:2])) < .6] or [9])
            at = next((o for o in (.75, .65, .9, 1.05, 1.2, 1.4, 1.6, 1.8, 2, 2.2, 2.5, 2.8, 3.1, 3.4, 3.7, 4) if o < n_ / 2 and clash(o) > .16), .75)
            a = p + q * at - [0, 0, .07]; c = p + q * at + nrm * .55
            o_ = -nrm[:2] * .30; low = round(float(height(*w2(b, *(c[:2] + o_)))) - z, 2) + .02      # finished ground at the outlet, from this building's first floor
            s.mesh('EX', 'downspouts', 'hf', [(np.concatenate([box_tris(c[0] - .05, c[1] - .05, low + .10, c[0] + .05, c[1] + .05, c[2] - .42), beam_tris((c[0], c[1], c[2] - .42), a, .09, .09)]), (.9, .9, .89, 1))], trust='assumed', tags=['4 in. round, G1.1 and A1.4'])
            q0 = c[:2] + nrm[:2] * .02; q1 = c[:2] - nrm[:2] * .59; v_ = np.abs(u[:2]) * .1524; lo_, hi_ = np.minimum(q0, q1) - v_, np.maximum(q0, q1) + v_      # precast splash block, 12 x 24 in.
            rim = [box_tris(*lo_, low, *hi_, low + .035)] + [box_tris(*np.minimum(q0 + k * v_ * .8, q1 + k * v_ * .8) - np.abs(v_) * .2, low + .035, *np.maximum(q0 + k * v_ * .8, q1 + k * v_ * .8) + np.abs(v_) * .2, low + .08) for k in (1, -1)]
            s.mesh('EX', 'splash_blocks', 'hf', [(np.concatenate(rim), (.72, .71, .68, 1))], trust='assumed', tags=['Concrete splash block (A1.4), typical 12 x 24 in.'])
    arch.edge_soffits(s, i)
    dm = {}; first = len(R)
    for e in E:
        u = unit_of(b, int(e['level'][1]), e['c'][0], e['c'][1], W) if e['level'][0] == 'L' and e['category'] in INTERIOR and not e.get('common') else None
        r = put(e, b, org, th, z, u)
        if 'sign_floor' in e: r['unit'] = r['label'] = unit_of(b, e['sign_floor'], e['c'][0], e['c'][1], W); r['facing'] = e['facing']
        if 'key' in e: dm[e['key']] = r['id']
        if 'host' in e: r['host_id'] = e['host']; r['door'] = 'entry'
    for r in R[first:]:
        if r['host_id']: r['host_id'] = dm[r['host_id']]
    for e, k in extra: put(e, k, org, th, (MFFE[k] - DATUM) * F if k in MFFE else z)
    for lv in (1, 2, 3):
        z0, ze = i['levels'][lv]
        for hx in (0, 1):
            for hy in (0, 1):
                xa, xb = (((0, 14.02), (16.62, W)) if i['two_bed'] else ((0, 10.16), (12.75, W)))[hx]; ya, yb = ((0, 7.4), (7.6, i['depth']))[hy]
                ar, c = max(((ar, tuple(c)) for c, ar, cp in i['rooms'][lv] if xa <= c[0] <= xb and ya <= c[1] <= yb and not cp), key=lambda q: q[0])
                p = w2(b, *c); look = w2(b, c[0], c[1] + (1 if hy else -1)) - p; u = unit_of(b, lv, (xa + xb) / 2, (ya + yb) / 2, W)
                apartments.append(dict(unit=u, building=b, level=f'L{lv}', type=('2BR/2BA' if b == '7' else '1BR/1BA') + (' Type A' if u in ('713', '813') else ''),
                                       spawn_m=[round(float(p[0]), 3), round(z + z0 + .03, 3), round(float(-p[1]), 3)], look_m=[round(float(look[0]), 3), 0, round(float(-look[1]), 3)],
                                       floor_m=round(z + z0, 3), ceiling_m=round(z + ze, 3), fixtures=0, has_entry=True,
                                       corners_m=[[round(float(w2(b, *q)[0]), 3), round(float(-w2(b, *q)[1]), 3)] for q in ((xa, ya), (xb, ya), (xb, yb), (xa, yb))]))

# --- site -----------------------------------------------------------------------------------------
def smesh(cat, T, col, bld='SITE', level='EX', **k):
    if T is None or not len(T): return
    b = Builder(store); b.mesh(level, cat, 'hm', [(T, col)], uniform=True, trust='plans', **k); put(b.e[0], bld, (0, 0), 0, 0)

def one(cat, kind, G, p, r, bld='SITE', z=None, **k):
    b = Builder(store); b.mesh('EX', cat, kind, G, **k); return put(b.e[0], bld, p, math.radians(r), float(height(*p)) if z is None else z)

for l, c, o in (('V-PVMT-GRVL-PATT', (.66, .63, .57, 1), .10), ('V-PVMT-ASPH-PATT', (.27, .27, .28, 1), .105), ('V-PVMT-CONC-PATT', (.72, .71, .68, 1), .11), ('V-SITE-WALK-PATT', (.74, .73, .70, 1), .115)):
    for a in hat(l):
        if area(a) > 30: smesh('existing_paving', drape(a, o), c, existing=True)
g = []      # the lawn around the lots is there from the start
for i in range(nz - 1):
    for j in range(nx - 1):
        if not LOTMASK[i:i + 2, j:j + 2].any():
            v = [(gx[j + q], -gz[i + p], HE[i + p, j + q] + .012) for p, q in ((0, 0), (0, 1), (1, 1), (1, 0))]; g += [(v[0], v[2], v[1]), (v[0], v[3], v[2])]
smesh('existing_lawn', np.array(g), (.40, .50, .29, 1), existing=True)

paved, conc = [], []; cond = ins('CONDENSOR 2 BED')
for a in hat('SITE-HTCH-GRVL', 'GRAVEL'):
    smesh('gravel_parking' if area(a) > 60 else 'sidewalks', drape(a, .07), (.69, .66, .60, 1)); paved.append(a)
for a in hat('SITE-HTCH-GRVL', 'HOUND'):
    if area(a) > 60: smesh('yard_gravel', drape(a, .06), (.60, .57, .52, 1), bld=nearest(a.mean(0))[3], level='F0'); paved.append(a)
for a in hat('SITE-HTCH-CONC-HD'):      # heavy duty concrete at the dumpsters
    k = min((('B9', (-492, 51)), ('B12', (235, 34)), ('B15', (595, 30)), ('C', (-77, 104)), ('SITE', (-64, 58))), key=lambda q: np.hypot(*(a.mean(0) / F - q[1])))[0]
    smesh('paving' if k in ('SITE', 'C') else 'struct_slab', drape(a, .10), (.74, .74, .72, 1), bld='SITE' if k in ('SITE', 'C') else k); paved.append(a)
for a in hat('SITE-HTCH-CONC', 'AR-CONC'):
    d, x, y, b = nearest(a.mean(0)); ar = area(a)
    if any(inside(a, *p) for p, r in cond): smesh('condenser_pad', drape(a, .10), (.74, .74, .72, 1), bld=b, level='F0')
    elif (ar < 120 and d < 2.6 and len(a) >= 12) or ar < 30: continue      # porch slabs are part of the building
    else: smesh('sidewalks', drape(a, .09), (.76, .75, .73, 1)); conc.append(a)
    paved.append(a)
conc += [a for a in hat('SITE-STRIPE-PARKING', 'ANSI31') if area(a) > 30]
for p, r in cond:
    put(dict(level='EX', category='condensers', shape='box', c=(0, 0, .40), size=(.74, .80, .74), trust='plans'), nearest(p)[3], p, math.radians(r), float(height(*p)) + .11)
for p in civil:      # painted lines on concrete; the lines on gravel only mark the stalls
    if p[0] == 'SITE-STRIPE-PARKING' and p[1] in ('line', 'closed') and 'SIGN' not in str(p[4]):
        a = pts(p)
        if len(a) > 1 and any(inside(q, *a.mean(0)) for q in conc): smesh('pavement_markings', ribbon(a, .10, .105), (.93, .93, .90, 1))
for p, r in ins('*U17'): put(dict(level='EX', category='wheel_stops', shape='box', c=(0, 0, .15), size=(1.83, .15, .15), color='#8a6a45'), 'SITE', p, math.radians(r), float(height(*p)))
for p, r in ins('SITE_CONCRETE WHEELSTOP'): put(dict(level='EX', category='wheel_stops', shape='box', c=(0, 0, .17), size=(1.83, .14, .15), color='#c9c7c0'), 'SITE', p, math.radians(r), float(height(*p)))
for p, r in ins('SITE_SIGN'): one('site_signs', 'hf', [(box_tris(-.025, -.025, 0, .025, .025, 2.1), (.55, .56, .57, 1)), (box_tris(-.15, -.035, 1.5, .15, -.027, 2.0), (.10, .30, .62, 1))], p, r + 180)
for p, r in ins('ELECMTR Apartments'):
    b = nearest(p)[3]; put(dict(level='EX', category='electrical_gear', shape='box', c=(0, 0, 1.25), size=(1.8, 1.5, .28)), b, p, math.radians(r), (FFE[b] - DATUM) * F)
for p, r in ins('XFRPMX'):
    if not inlot(*p): one('existing_utilities', 'hf', [(box_tris(-.6, -.6, 0, .6, .6, 1.1), (.25, .36, .27, 1))], p, r, existing=True)
# Planting (L100, L101, L200): the drawing's symbols by species, (code, width, height in) at the size of the planting schedule.
# SIMP-002 is taken as the Natchez crape myrtle and SIMP-080 as the cherry laurel from the order of their callouts on L100.
PLANTS = {'SHRUB-LRG-003': ('AZAR', 24, 21), 'SHRUB-LRG-004': ('VIBD', 30, 32), 'SHRUB-LRG-023': ('PODM', 16, 16), 'SHRUB-LRG-024': ('VIBM', 16, 11), 'SHRUB-LRG-064': ('OSMC', 20, 16), 'SHRUB-SML-041': ('CARO', 18, 10), 'SHRUB-SML-104': ('AZAS', 18, 11),
          'SHRUB-SML-106': ('AZAV', 20, 15), 'SHRUB-SML-107': ('PYRN', 16, 11), 'SHRUB-SML-103': ('ILEC', 18, 18), 'SHRUB-SML-110': ('LANC', 24, 14), 'TREE-PALM-101': ('SABP', 110, 178), 'TREE-SIMP-003': ('QUEF', 66, 114), 'TREE-SIMP-005': ('JUNV', 48, 112),
          'TREE-SIMP-024': ('PINP', 62, 112), 'TREE-SIMP-026': ('LAGT', 60, 108), 'TREE-SIMP-002': ('LANA', 72, 132), 'TREE-SIMP-080': ('PRUC', 44, 90)}
def plant(code, w, h, q):
    k = .92 + .16 * ((q[0] * 7.31 + q[1] * 3.77) % 1); w, h = w * .0254 * k, h * .0254 * k
    put(dict(level='EX', category='landscape', shape='box', c=(0, 0, h / 2 + .03), size=(w, h, w), fixture='plant_' + code, plant=code, color='#ffffff'), 'SITE', q, 0, float(height(*q)))
spots = []
for p in civil:
    if p[1] != 'insert' or not p[3][0].startswith('LAFX'): continue
    q = pts(p)[0]; n = p[3][0][5:]
    if X0 + 2 < q[0] < X1 - 2 and -Z1 < q[1] < -Z0: plant(*PLANTS[n], q); spots.append(q)
# Asiatic jasmine in the hatched groundcover beds: the plant schedule's 1,013 (owner, 2026-12-18), spread evenly and staggered
# over all of them. At the schedule's 18 in on center the beds would take about 2,450, so the plants stand farther apart.
JASMINE, beds = 1013, [a for a in sorted(hat('LP-PATT-GRND'), key=area, reverse=True) if inlot(*a.mean(0))]
def jasmine(S):
    out = {}; tree = np.array(spots)
    for a in beds:      # the whole grid over the bed at once
        J, I = np.mgrid[int(a[:, 1].min() / (S * .866)) - 1:int(a[:, 1].max() / (S * .866)) + 2, int(a[:, 0].min() / S) - 1:int(a[:, 0].max() / S) + 2]
        Q = np.stack([(I + .5 * (J % 2)) * S, J * S * .866], -1).reshape(-1, 2); ok = inside(a, Q[:, 0], Q[:, 1])
        ok[ok] = np.hypot(*(Q[ok][:, None] - tree[None]).transpose(2, 0, 1)).min(1) >= .28
        for i, j, q in zip(I.ravel()[ok], J.ravel()[ok], Q[ok]): out.setdefault((int(i), int(j)), q)
    return list(out.values())
gap = 48 * .0254; row = jasmine(gap)
while len(row) < JASMINE: gap -= .05 * .0254; row = jasmine(gap)
skip = {round((k + .5) * len(row) / (len(row) - JASMINE)) for k in range(len(row) - JASMINE)}      # the few over the count, left out evenly
row = [q for k, q in enumerate(row) if k not in skip]; jas = len(row)
for q in row: plant('TRAA', 24, 7, q)
print('jasmine spacing', round(gap / .0254, 1), 'in')
print('plants', len(spots), 'jasmine', jas)
for a in hat('L-MULCH-AREA'):
    if area(a) > 25 and inlot(*a.mean(0)): smesh('mulch', drape(a, .065), (.36, .25, .18, 1)); paved.append(a)
# L100 hatches no mulch under about half of the jasmine beds; the owner wants it there too (2026-12-18), so it is marked assumed
drawn = [a for a in hat('L-MULCH-AREA') if area(a) > 25 and inlot(*a.mean(0))]
for a in beds:
    if area(a) > 10 and not any(inside(m, *a.mean(0)) for m in drawn): smesh('mulch', drape(a, .065), (.36, .25, .18, 1)); R[-1]['trust'] = 'assumed'; paved.append(a)

site_mep.build(smesh, one, inlot)

# structures A to D on the civil drawing's outlines: (key, kind, local origin, point along local +x, mirrored)
for key, kind, o, q, mir in (('A12', 'A', (178.3, 33.3), (178.9, 49.6), 0), ('A15', 'A', (664.1, 24.4), (664.6, 40.6), 0), ('B12', 'B', (226.9, 26.4), (242.9, 25.8), 0), ('B15', 'B', (586.9, 21.8), (602.9, 21.2), 1),
                             ('B9', 'B', (-487.1, 39.0), (-479.0, 52.8), 1), ('C', 'C', (-106.9, 92.4), (-84.0, 95.3), 0), ('D', 'D', (-521.4, 102.4), (-549.2, 54.8), 0)):
    t = math.atan2(q[1] - o[1], q[0] - o[0]); p = np.array(o) * F; c = p + [math.cos(t) * 2.4 - math.sin(t) * 1.8, math.sin(t) * 2.4 + math.cos(t) * 1.8]; h = float(height(*c)) + .12
    for e in structures.build(kind, store, bool(mir)): put(e, key, p, t, h)

wood = (.55, .42, .28, 1)      # temporary construction fence along the lot lines (assumed)
SF = [(box_tris(-1.5, -.006, 0, 1.5, .006, .75), (.10, .10, .11, 1))] + [(box_tris(x - .02, -.03, 0, x + .02, .01, .9), wood) for x in (-1.48, 0, 1.48)]
TF = [(np.concatenate([box_tris(-1.5, -.025, 0, -1.45, .025, 1.83)] + [box_tris(-1.5, -.015, z, 1.5, .015, z + .03) for z in (.08, .9, 1.8)] + [box_tris(x, -.004, .08, x + .008, .004, 1.83) for x in np.arange(-1.4, 1.5, .15)]), (.62, .64, .66, 1))]
def fence(l, cat, G, off, ph, trust):
    l = dense(np.asarray(l, float), 3.0)
    for a, b in zip(l, l[1:]):
        w = np.hypot(*(b - a))
        if w < .4: continue
        d = (b - a) / w; n = np.array([-d[1], d[0]]); m = (a + b) / 2; n = n if inlot(*(m + n)) else -n
        r = one(cat, 'hm', G, m + n * off, math.degrees(math.atan2(d[1], d[0])), z=float(height(*(m + n * off), HE)), trust=trust, temporary=True); r['size'][0] = round(float(w), 4); r['phase'] = ph
for l in LOTS: fence(np.vstack([l, l[:1]]), 'temp_fence', TF, .25, 'PH2' if l[:, 0].mean() < 0 else 'PH1', 'assumed')
# Silt fence: the SILT FENCE lines of the civil drawing for buildings 12 to 15 (C511) and for the west, north and road sides of
# the lot of 7 to 11; its spur past the pond is gone in the construction set and its east side now comes down along Alley 2 and
# back beside the stone path (C110 and C510 of 10.23.26, read off the sheet in feet), no longer along the road to Hamlet Row.
SILT_EAST = [(-70, 142), (-61, 126), (-58, 100), (-55, 76), (-52, 52), (-49, 30), (-44, -14), (-40, -38), (-38, -55), (-48, -66), (-70, -76), (-101, -85), (-142, -94), (-174, -103), (-201, -112), (-223, -121), (-256, -125)]
for q in civil:
    if q[0] != 'SILT FENCE' or q[1] not in ('line', 'closed'): continue
    l = pts(q) / F
    if l[0][0] == l[:, 0].max() and l[0][0] < -150 or not len(l): continue
    if l[:, 0].max() > 0 and l[:, 0].min() < 0: continue      # the old road side east of the stone path
    if l[:, 0].max() < 0:
        l = np.array([v for v in l if not (v[0] > -230 and v[1] < -120)] if l[:, 1].max() < -100 else l)      # stops where the path side joins
        if len(l) and l[:, 0].max() < -405 and l[:, 1].max() > 178: l = l[:-3]      # the spur past the pond
    if len(l) > 1: fence(l * F, 'silt_fence', SF, 0., 'PH2' if l[:, 0].mean() < 0 else 'PH1', 'plans')
fence(np.array(SILT_EAST) * F, 'silt_fence', SF, 0., 'PH2', 'plans')
for poly, z, b in pads:
    if b[0] != 'M': o, t, L, D = PLACE[b]; put(dict(level='F0', category='building_pad', shape='box', c=(L / 2, D / 2, -.40), size=(L + 2, .30, D + 2), trust='assumed'), b, o, t, z)

lawn = LOTMASK.copy()      # sod under everything but the buildings: paving and beds lie a little higher
for _ in range(3):      # and the strip along the lot line that the grading disturbs
    for ax in (0, 1):
        for sh in (-1, 1): lawn |= np.roll(lawn, sh, ax)
under = np.any([inside(p, GX, GN) for p, *_ in pads], 0); lawn &= ~under
while True:      # a cell with three sod corners is drawn as the one triangle between them, which must lie on the ground's own diagonal (corners 0 and 2) or it stands proud of the beds beside it; so the sod runs on under the slab there
    c0, c1, c2, c3 = lawn[:-1, :-1], lawn[:-1, 1:], lawn[1:, 1:], lawn[1:, :-1]; add = np.zeros_like(lawn); add[:-1, :-1] |= ~c0 & c1 & c2 & c3; add[1:, 1:] |= c0 & c1 & ~c2 & c3; add &= under
    if not add.any(): break
    lawn |= add
# where no grass blades stand: a mask finer than the sod's own grid, over the beds, paving and walks and 6 in around them
FINE = .3; fx, fy = np.meshgrid(X0 + FINE * (np.arange(int((X1 - X0) / FINE)) + .5), -(Z0 + FINE * (np.arange(int((Z1 - Z0) / FINE)) + .5))); bare = np.zeros(fx.shape, bool)
def clear(a):
    j0, j1 = (int((v - X0) / FINE) for v in (a[:, 0].min() - .3, a[:, 0].max() + .6)); i0, i1 = (int((-v - Z0) / FINE) for v in (a[:, 1].max() + .3, a[:, 1].min() - .6)); w = (slice(max(i0, 0), max(i1, 0)), slice(max(j0, 0), max(j1, 0)))
    if fx[w].size: bare[w] |= np.any([inside(a, fx[w] + u, fy[w] + v) for u in (-.15, 0, .15) for v in (-.15, 0, .15)], 0)
for a in paved + conc + [p for p, *_ in pads]: clear(np.asarray(a, float))
for r in R:      # porch slabs, condenser pads, structures' slabs
    if r['category'] in ('patio_slab', 'condenser_pad', 'struct_slab') and not r.get('fixture'):
        t = math.radians(r['rot_y']); u, v = np.array([math.cos(t), math.sin(t)]) * r['size'][0] / 2, np.array([-math.sin(t), math.cos(t)]) * r['size'][2] / 2; c = np.array([r['center'][0], -r['center'][2]])
        clear(np.array([c - u - v, c + u - v, c + u + v, c - u + v]))
buildings = {b: dict(label=f'Building {b}', ff=FFE[b], rot_cw_deg=round(-math.degrees(PLACE[b][1]), 2), floors=3) for b in FFE}
for k, n in (('M14', 'Maintenance (Bldg 14)'), ('M15', 'Maintenance (Bldg 15)')): buildings[k] = dict(label=n, ff=MFFE[k], rot_cw_deg=0, floors=1)
for k, n in (('A12', 'Structure A (Bldg 12)'), ('A15', 'Structure A (Bldg 15)'), ('B12', 'Structure B (Bldg 12)'), ('B15', 'Structure B (Bldg 15)'), ('B9', 'Structure B (west lot)'), ('C', 'Structure C'), ('D', 'Structure D')):
    buildings[k] = dict(label=n, ff=round(min(r['center'][1] - r['size'][1] / 2 for r in R if r['building'] == k and r['category'] != 'struct_footing') / F + DATUM, 2), rot_cw_deg=0, floors=1)
meta = dict(project='Habersham Row Phase 2', units='meters', up_axis='y', origin=dict(state_plane_ft=[2068300, 217150], elevation_ft=DATUM, note='x = east, z = south; y = elevation - 10 ft'), buildings=buildings, apartments=apartments,
            terrain=dict(origin_m=[X0, Z0], cell_m=CELL, nx=nx, nz=nz, heights_m=[round(float(v), 3) for v in HF.ravel()], existing_m=[round(float(v), 3) for v in HE.ravel()], lawn=np.packbits(lawn.ravel().astype(np.uint8)).tolist(),
                         no_grass=dict(cell_m=FINE, nx=bare.shape[1], nz=bare.shape[0], bits=np.packbits(bare.ravel().astype(np.uint8)).tolist()), lawn_activities=[], grading=[], datum_ft=DATUM, spots=[], floor_levels=[[round(float(footp[b].mean(0)[0]), 2), round(float(-footp[b].mean(0)[1]), 2), FFE[b], b] for b in FFE]),
            note="Walls, doors, windows, roofs, stairs and balconies from the architect's SketchUp models; site from the civil drawing; structures A to D from their sheets. Trust on each record: model, plans or assumed.")
import door_hardware; door_hardware.apply(R)      # door, frame and entry door model names (Pipeline/blender/doors.py)
json.dump(dict(meta=meta, elements=R), open(sys.argv[1], 'w'))
print(len(R), 'records', len(store.seen), 'models', store.tris, 'model triangles', len(apartments), 'apartments; height', HF.min().round(2), HF.max().round(2), 'cut/fill', (HF - HE).min().round(2), (HF - HE).max().round(2))
print(dict(collections.Counter(r['category'] for r in R)))
