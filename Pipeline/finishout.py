"""Adds the bath, closet and window finish-out and the attic hatches and golf parking lights to the element records,
placed from the parts already modeled (tubs and showers, toilets, sinks, washers and dryers, windows, carpet rooms,
drywall, door frames), then links them to the schedule (activity_rules.csv). Models: Pipeline/blender/finish.py.

Run after link_elements.py:  py -3.12 finishout.py ../JobData/data/elements.json ../JobData/data/schedule.json activity_rules.csv
Running it again replaces what it added before (records with 'finishout': true).

Placement (interior finish schedule; A6.0-A6.2):
- Showers in bathroom 1: 70 in. clear glass sliding door across the opening (Type A accessible units: 36 in. rod and
  curtain). Bathroom 2 tub/showers: 5 ft curved rod and curtain, rod 76 in. up (assumed height).
- Positions from the A1.0 unit plans: paper holder 26 in. up beside the toilet on the vanity side; 24 in. towel bar
  48 in. up on the wall across from the toilet, with a robe hook 68 in. up beside it toward the tub or shower; hand
  towel ring 52 in. up on the wall beside the lavatory (heights assumed).
- Blinds in every window. Wire shelf and rod at 5'-9" along the long wall of each walk-in closet, across from its
  door; a wire shelf at 5'-9" over each washer and dryer.
- Baseboard: 1x6 on the first floor, 1x4 above (Alabaster), on every wall face in the apartments, stopped at doors.
- Attic access door 22x30 in the third floor breezeway ceiling (one per building; position assumed).
- Golf parking lights (type M) at Structure D: one in each of its 7 bays, on the ceiling.
- Pantry shelving (A6.0/A6.1 detail 14): five 12 in. vinyl coated wire shelves, tops at 18, 34, 50, 66 and 82 in., on the
  wall across from the pantry door. Pantries are the small LVT rooms with one door and nothing else in them: the
  3'-3" x 7' walk-in of buildings 8-15 and the 23 x 29 in. reach-in of building 7.
- Attic draftstops (A4.0 breezeway section, A5.2 detail 6): 1/2 in. gypsum board in line with both breezeway walls, from
  the ceiling up to the underside of the breezeway roof trusses, each with a 24 x 48 in. Cendrex PFI 1 hr access door at
  the ridge centerline, sitting on the ceiling (the attic walkway). Shape from the breezeway truss records.
- Project sign (C200 location, C820 detail): "Habersham Row" double-face sign, 72 x 27 in. face between 5 in. vinyl
  posts, with the Now Leasing rider, and two type S bullet lights (E5.1) on stakes, one in front of each face
  (position of the lights assumed). The sign's spot is read off C200 at 1 in. = 20 ft.
- Breezeway ceilings on the first and second floors: under the walkway and landing framing of the floor above, the same
  smooth painted ceiling as the third floor breezeway (finish schedule lists the third floor only; added at the
  owner's request), installed and painted with the third floor one (Hardie soffit, Exterior Paint)."""
import json, math, sys, collections, re
import numpy as np

IN, FT = .0254, .3048
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import link_elements as LE
import plates_on_tile

NEW_CATS = {'shower_doors': ('Shower doors and rods', 'interior', '#cfd8dc'), 'paper_holders': ('Paper holders', 'interior', '#b4b2ab'),
            'towel_bars': ('Towel bars, rings and robe hooks', 'interior', '#b4b2ab'), 'blinds': ('Window blinds', 'interior', '#f2f0ea'),
            'closet_shelving': ('Wire shelving', 'interior', '#f2f2f0'), 'baseboard': ('Baseboard', 'interior', '#edeae0'),
            'attic_access': ('Attic access doors', 'interior', '#f2f2f0'), 'struct_lights': ('Structure lights', 'site', '#f2f2f0'),
            'draftstops': ('Attic draftstops', 'interior', '#e6e4dc'), 'project_sign': ('Project sign and lights', 'site', '#9fab8c'),
            'struct_electric': ('Structure receptacles, switches and panels', 'site', '#f2f2ef'), 'struct_hvac': ('Structure HVAC', 'site', '#f4f4f2'),
            'struct_cctv': ('Structure cameras', 'site', '#f4f4f2'), 'shower_rods': ('Shower rods and curtains', 'interior', '#cfd8dc'),
            'base_shoe': ('Base shoe', 'interior', '#f3f3f0'), 'grab_bars': ('Grab bars', 'interior', '#b9bcbf'), 'grab_bar_blocking': ('Grab bar blocking', 'interior', '#c9a56b'),
            'footing_trench': ('Footing trenches', 'site', '#5a4a38'), 'footing_rebar': ('Footing rebar', 'site', '#7a4a2e'), 'slab_forms': ('Slab edge forms', 'site', '#b08850'),
            'wire_mesh': ('Slab wire mesh', 'site', '#6f6a64'), 'termite_treatment': ('Termite treatment', 'site', '#8fa35a'),
            'deliveries': ('Material on site (deliveries)', 'site', '#c8a26a'), 'inspections': ('Inspections and meetings', 'site', '#f2c230'),
            'cleaning': ('Cleans', 'site', '#3f8fd6'), 'punch_lists': ('Punch lists', 'site', '#ef7d22'),
            'splash_blocks': ('Splash blocks', 'exterior', '#b9b7b0'), 'sprinkler_loops': ('Sprinkler loop under the breezeway', 'mep', '#d1342f'), 'data_sleeves': ('Data sleeves under the breezeway', 'mep', '#e87a2c'),
            'floor_transitions': ('Floor transitions', 'interior', '#8f7a63')}
PRIMED, ALABASTER = '#f3f3f0', '#edeae0'      # trim and doors: primed until Paint Trim & Doors, then Alabaster (interior finish schedule)
ACTS = []
META = {}
SIGN = dict(center=(-143.50, 3.353, 33.19), rot=90.0)      # C200: the bar south of building 7, long side north-south; ground from the grading surface


def axes(rot):
    a = math.radians(rot); return np.array([math.cos(a), 0, -math.sin(a)]), np.array([math.sin(a), 0, math.cos(a)])


def rot_of(n): return round(math.degrees(math.atan2(n[0], n[2])), 3)


class Walls:
    """Vertical drywall faces of one building and level."""
    def __init__(s, recs):
        s.r = [e for e in recs if e['size'][2] < .03 and e['size'][1] > .3]
        s.c = np.array([e['center'] for e in s.r]); s.u = np.array([axes(e['rot_y'])[0] for e in s.r]); s.n = np.array([axes(e['rot_y'])[1] for e in s.r])
        s.L = np.array([e['size'][0] / 2 for e in s.r]); s.H = np.array([e['size'][1] / 2 for e in s.r]); s.t = np.array([e['size'][2] / 2 for e in s.r])

    def find(s, p, along, reach=.8, ahead=False):
        """Nearest wall face crossing the line p + k*along (|k| < reach) that faces back toward p: (point on the face, its normal)."""
        if not len(s.r): return None
        along = np.asarray(along, float); d = p - s.c; dn = (d * s.n).sum(1); du = (d * s.u).sum(1); dy = d[:, 1]
        par = np.abs((s.n * along).sum(1)) > .9
        ok = par & (np.abs(du) < s.L + .02) & (np.abs(dy) < s.H) & (np.abs(dn) < reach)
        if ahead: ok &= ((s.c - p) * along).sum(1) > .05
        if not ok.any(): return None
        i = np.where(ok)[0][np.argmin(np.abs(dn[ok]))]; sg = 1 if dn[i] > 0 else -1; n = s.n[i] * sg
        return p - n * (abs(dn[i]) - s.t[i]), n


def rec(E, base, cat, fixture, center, size, rot, n, trust='assumed', **k):
    r = dict(id=f"{base['building']}.{k.pop('level', base['level'])}.{cat}.F{n:05d}", building=base['building'], level=None, category=cat, discipline='building', shape='box',
             center=[round(float(v), 4) for v in center], size=[round(float(v), 4) for v in size], rot_y=round(float(rot), 3), host_id=None, source='plans', trust=trust, tags=[],
             finishout=True, links=[], **k)
    r['level'] = r['id'].split('.')[1]
    if fixture: r['fixture'] = fixture
    if base.get('unit') and 'unit' not in k: r['unit'] = base['unit']
    E.append(r); return r


def build(E):
    out = []; n = [0]
    def add(*a, **k): n[0] += 1; return rec(out, *a, n[0], **k)
    by = collections.defaultdict(list)
    for e in E: by[(e['building'], e['level'])].append(e)
    walls = {k: Walls([e for e in v if e['category'] == 'drywall']) for k, v in by.items()}
    ufloor = {}
    for e in E:
        if e['category'] in ('floor_finish', 'carpet') and e.get('unit'): ufloor[e['unit']] = max(ufloor.get(e['unit'], -1e9), e['center'][1] + e['size'][1] / 2)
    for e in E:
        cat, f = e['category'], e.get('fixture', ''); c = np.array(e['center']); w, h, d = e['size']; ux, uz = axes(e['rot_y']); floor = ufloor.get(e.get('unit'), c[1] - h / 2)
        W = walls.get((e['building'], e['level']))
        if cat == 'tubs_showers':
            if f.startswith('shower_ada'):
                add(e, 'shower_rods', 'shower_rod_straight', c + uz * (d / 2 - 1 * IN) + [0, -h / 2 + 76.5 * IN / 2, 0], (w, 76.5 * IN, 4 * IN), e['rot_y'])
            elif f.startswith('shower'):
                add(e, 'shower_doors', 'hg-shower-door-60', c + uz * (d / 2 - 2 * IN) + [0, -h / 2 + 36 * IN, 0], (w, 72 * IN, 3 * IN), e['rot_y'], trust='plans')
            elif f.startswith('tub_shower'):
                add(e, 'shower_rods', 'shower_rod_curved', c + uz * (d / 2 - 1 * IN) + [0, -h / 2 + 76.5 * IN / 2, 0], (w, 76.5 * IN, 8 * IN), e['rot_y'])
        elif cat == 'toilets' and W:
            near = [x for x in by[(e['building'], e['level'])] if x['category'] == 'cabinets' and x.get('unit') == e.get('unit') and np.linalg.norm((np.array(x['center']) - c)[[0, 2]]) < 1.2]
            p = c + uz * .12; p[1] = floor + 26 * IN; hit = None
            for x in near:      # the vanity beside the toilet: the holder goes on its side panel
                dx = np.array(x['center']) - c
                if x['fixture'].startswith('cab_b') and abs(dx @ uz) < .3 and .3 < abs(dx @ ux) < 1.2:
                    sg = 1 if dx @ ux > 0 else -1; q = c + ux * (dx @ ux - sg * x['size'][0] / 2) + uz * .12; q[1] = p[1]; hit = (q, -ux * sg); break
            hit = hit or W.find(p, ux, .75)
            if hit: q, nn = hit; add(e, 'paper_holders', 'paper_holder', q + [0, 1.3 * IN, 0], (7.5 * IN, 2.6 * IN, 2.6 * IN), rot_of(nn))
            # 24 in. towel bar 48 in. up and robe hook beside it, on the wall across from the toilet (A1.0 plans), clear of the door
            p = c.copy(); p[1] = floor + 48 * IN; hit = W.find(p, uz, 2.6, ahead=True)
            if hit:
                q, nn = hit; along = np.cross([0, 1, 0], nn); along /= np.linalg.norm(along)
                tub = [np.array(x['center']) for x in by[(e['building'], e['level'])] if x['category'] == 'tubs_showers' and x.get('unit') == e.get('unit') and np.linalg.norm((np.array(x['center']) - c)[[0, 2]]) < 3]
                sg = (1 if (min(tub, key=lambda t: np.linalg.norm(t - c)) - q) @ along > 0 else -1) if tub else 1
                doors = [np.array(fr['center']) for fr in by[(e['building'], e['level'])] if fr['category'] == 'door_frames' and abs((np.array(fr['center']) - q) @ nn) < .3 and abs((np.array(fr['center']) - q) @ along) < 1.5]
                for shift in (0, .25, -.25, .5, -.5, .75, -.75):
                    qq = q + along * shift
                    if all(abs((d - qq) @ along) > .62 for d in doors): break
                else: qq = None
                if qq is not None:
                    add(e, 'towel_bars', 'towel_bar_24', qq + [0, .7 * IN, 0], (28.5 * IN, 1.4 * IN, 3 * IN), rot_of(nn), trust='plans')
                    h = qq + along * sg * 22 * IN; h[1] = floor + 68 * IN
                    if all(abs((d - h) @ along) > .55 for d in doors): add(e, 'towel_bars', 'robe_hook', h, (1.6 * IN, 3.2 * IN, 2.4 * IN), rot_of(nn), trust='plans')
        elif cat == 'plumbing_fixtures' and f.startswith('sink_lav') and W:
            # hand towel ring on the side wall beside the lavatory, on the side away from the toilet (A1.0 plans)
            toil = [np.array(x['center']) for x in by[(e['building'], e['level'])] if x['category'] == 'toilets' and x.get('unit') == e.get('unit') and np.linalg.norm((np.array(x['center']) - c)[[0, 2]]) < 1.6]
            best = None
            for sg in (1, -1):
                p = c + uz * .05; p[1] = floor + 52 * IN; hit = W.find(p, ux * sg, 1.5, ahead=True)
                if not hit: continue
                dist = (hit[0] - p) @ (ux * sg)
                if any(0 < (t - c) @ (ux * sg) < dist for t in toil): continue
                if best is None or dist < best[0]: best = (dist, hit)
            if best:
                q, nn = best[1]; q = q + uz * .1; add(e, 'towel_bars', 'towel_ring', q, (6.4 * IN, 8 * IN, 2.6 * IN), rot_of(nn), trust='plans')
        elif cat == 'windows':
            add(e, 'blinds', 'blinds__' + f[3:], c, e['size'], e['rot_y'], trust='plans')
    # walk-in closets: carpet rooms about 5'-3" x 5'-11"; the shelf goes on a long wall away from the door
    frames = collections.defaultdict(list)
    for e in E:
        if e['category'] == 'door_frames': frames[(e['building'], e['level'])].append(e)
    for e in E:
        if e['category'] != 'carpet': continue
        sx, _, sz = e['size']
        if not (1.3 < min(sx, sz) < 1.75 and 1.6 < max(sx, sz) < 2.2): continue
        c = np.array(e['center']); ux, uz = axes(e['rot_y']); floor = c[1] + e['size'][1] / 2
        long_ax, long_len, short_len = (ux, sx, sz) if sx >= sz else (uz, sz, sx); short_ax = uz if sx >= sz else ux
        door_side = 0
        for fr in frames[(e['building'], e['level'])]:
            d = np.array(fr['center']) - c; a, b = d @ long_ax, d @ short_ax
            if abs(abs(b) - short_len / 2) < .3 and abs(a) < long_len / 2: door_side = 1 if b > 0 else -1
        side = -door_side if door_side else 1
        q = c + short_ax * side * short_len / 2; L = int(round(long_len / IN - 1)); nn = -short_ax * side
        q[1] = floor + (69 - 9.6) * IN + 9.72 * IN / 2
        add(e, 'closet_shelving', f'wire_shelf_{L}r', q, (L * IN, 9.72 * IN, 13.4 * IN), rot_of(nn))
    # laundry: one shelf over each washer and dryer pair
    wd = collections.defaultdict(list)
    for e in E:
        if e['category'] == 'appliances' and e.get('fixture', '').split('_')[0] in ('washer', 'dryer'): wd[e.get('unit')].append(e)
    for u, es in wd.items():
        if not u: continue
        e = es[0]; ux, uz = axes(e['rot_y']); C = np.array([x['center'] for x in es]); a = C @ ux
        lo = min(a - np.array([x['size'][0] for x in es]) / 2); hi = max(a + np.array([x['size'][0] for x in es]) / 2)
        back = np.array(e['center']) - uz * e['size'][2] / 2; q = back + ux * ((lo + hi) / 2 - back @ ux); L = int(round((hi - lo) / IN + 2))
        q[1] = e['center'][1] - e['size'][1] / 2 + (69 - 9.6) * IN + 9.72 * IN / 2
        add(e, 'closet_shelving', f'wire_shelf_{L}', q, (L * IN, 9.72 * IN, 13.4 * IN), e['rot_y'])
    # baseboard on the apartments' wall faces, stopped at the door frames
    for (b, lv), recs in by.items():
        if lv not in ('L1', 'L2', 'L3'): continue
        wins = [(np.array(w['center']), w['size']) for w in recs if w['category'] == 'windows']
        def under_window(e):      # the short piece of wall below a window's sill
            c = np.array(e['center']); ux, uz = axes(e['rot_y'])
            return any(abs((w - c) @ ux) < .12 and abs((w - c) @ uz) < .3 and w[1] - z[1] / 2 < c[1] + e['size'][1] / 2 + .3 < w[1] for w, z in wins)
        dw = [e for e in recs if e['category'] == 'drywall' and e.get('unit') and e['size'][2] < .03 and (e['size'][1] > 1.5 or e['size'][1] > .3 and under_window(e))]
        if not dw: continue
        floor = min(e['center'][1] - e['size'][1] / 2 for e in dw); H = (5.5 if lv == 'L1' else 3.5) * IN
        frs = frames[(b, lv)]
        for e in dw:
            c = np.array(e['center']); bot = c[1] - e['size'][1] / 2
            if bot - floor > .08: continue
            ux, uz = axes(e['rot_y']); L = e['size'][0]; cuts = []
            for fr in frs:
                d = np.array(fr['center']) - c
                if abs(d @ uz) < .25:
                    fu, fz = axes(fr['rot_y']); half = abs(fr['size'][0] / 2 * (fu @ ux)) + abs(fr['size'][2] / 2 * (fz @ ux))
                    cuts.append((d @ ux - half, d @ ux + half))
            segs = [(-L / 2, L / 2)]
            for a0, a1 in cuts:
                segs = [s for x0, x1 in segs for s in ((x0, min(x1, a0)), (max(x0, a1), x1)) if s[1] - s[0] > .05]
            for x0, x1 in segs:
                q = c + ux * (x0 + x1) / 2; q[1] = bot + H / 2
                r = add(e, 'baseboard', None, q, (x1 - x0, H, e['size'][2] + 1.5 * IN), e['rot_y'], trust='plans'); r['color'] = PRIMED; r['paint_color'] = ALABASTER
    # attic access door in each building's third floor breezeway ceiling
    for b in sorted({e['building'] for e in E if e['category'] == 'ext_unit_doors'}):
        ds = [e for e in E if e['building'] == b and e['category'] == 'ext_unit_doors' and e['level'] == 'L3']
        if not ds: continue
        C = np.mean([x['center'] for x in ds], 0); fl = min(x['center'][1] - x['size'][1] / 2 for x in ds) - .012
        C[1] = fl + 8 * FT - .5 * IN; fr = next(x for x in E if x['category'] == 'door_frames' and x['building'] == b)
        add(dict(building=b, level='EX'), 'attic_access', 'attic_hatch', C, (24 * IN, 1 * IN, 32 * IN), fr['rot_y'])
    # golf parking lights: Structure D, one per 8 ft bay, on the ceiling at 9.96 ft
    pav = [e for e in E if e['building'] == 'D' and e['category'] == 'pavilion_structure']
    if pav:
        p = pav[0]; c = np.array(p['center']); ux, uz = axes(p['rot_y']); yc = c[1] - p['size'][1] / 2 + (1.2 + 9.96) * FT
        for i in range(7):
            q = c + ux * (i - 3) * 8 * FT; q[1] = yc - 1 * IN
            add(dict(building='D', level='EX'), 'struct_lights', 'disk_light_M', q, (9 * IN, 2 * IN, 9 * IN), p['rot_y'], trust='plans')['light'] = {'type': 'M'}
    pantries(E, by, frames, add)
    draftstops(E, add)
    sign(add)
    breezeway_ceilings(E, add)
    ancillary_electrical(E + out, add)
    base_shoe(E, add, out)
    doorway_floors(E, add)
    grab_bars(E, add, by)
    foundation_prep(E, add)
    schedule_markers(E, add)
    return out


def pantries(E, by, frames, add):
    """Five wire shelves on the wall across from the pantry door (A6.0/A6.1 detail 14)."""
    STUFF = ('hvac_equipment', 'water_heaters', 'plumbing_fixtures', 'toilets', 'tubs_showers', 'appliances', 'cabinets', 'ext_unit_doors', 'patio_doors')
    units = collections.defaultdict(list)
    for e in E:
        if e.get('unit'): units[e['unit']].append(e)
    for u, R in units.items():
        stuff = [np.array(e['center']) for e in R if e['category'] in STUFF and not (e['category'] == 'hvac_equipment' and e['size'][1] < .3)]
        for f in R:
            if f['category'] != 'floor_finish': continue
            a, b = sorted((f['size'][0], f['size'][2]))
            if not (.55 < a < 1.1 and .65 < b < 2.3): continue      # not the .51 m hall strips by the bath doors
            c = np.array(f['center']); ux, uz = axes(f['rot_y']); hx, hz = f['size'][0] / 2, f['size'][2] / 2
            if any(abs((p - c) @ ux) < hx + .05 and abs((p - c) @ uz) < hz + .05 and abs(p[1] - c[1]) < 2.5 for p in stuff): continue
            doors = []
            for d in frames[(f['building'], f['level'])]:
                dd = np.array(d['center']) - c; x, z = dd @ ux, dd @ uz
                if abs(abs(x) - hx) < .2 and abs(z) < hz: doors.append((ux, hx, hz, 1 if x > 0 else -1))
                elif abs(abs(z) - hz) < .2 and abs(x) < hx: doors.append((uz, hz, hx, 1 if z > 0 else -1))
            if len(doors) != 1: continue
            n, half, along, s = doors[0]
            q = c - n * s * half; q[1] = c[1] + f['size'][1] / 2 + 83 * IN / 2; L = int(round(2 * along / IN - 1))
            add(f, 'closet_shelving', f'pantry_shelves_{L}', q, (L * IN, 83 * IN, 13.4 * IN), rot_of(n * s), trust='plans')


def draftstops(E, add):
    """Gypsum draftstop in line with each breezeway wall, under the breezeway roof, with its 24 x 48 access door."""
    for b in sorted({e['building'] for e in E if e['category'] == 'roof_trusses'}):
        B = [e for e in E if e['building'] == b]
        r = collections.Counter(round(e['rot_y'], 3) for e in B if e['category'] == 'drywall').most_common(1)[0][0]
        ux, uz = axes(r); o = np.mean([e['center'] for e in B if e['category'] == 'drywall'], 0)
        T = [e for e in B if e['category'] == 'roof_trusses']; lx = lambda e: (np.array(e['center']) - o) @ ux
        wing = [e for e in T if e['size'][0] > 8]; cross = [e for e in T if e['size'][2] > 12]
        if not cross or not wing: continue
        X = cross[0]; W, H = X['size'][2], X['size'][1]; zc = (np.array(X['center']) - o) @ uz
        ceil = min(e['center'][1] - e['size'][1] / 2 for e in B if e['category'] == 'attic_insulation')
        bot, top = X['center'][1] - H / 2, X['center'][1] + H / 2
        heel = bot + .12 * H - ceil - .2; peak = top - ceil - .2; Z = W / 2 - .05      # under the top chords (A truss heel and ridge from the truss shapes)
        for xw in (min(lx(e) + e['size'][0] / 2 for e in wing if lx(e) < 0), max(lx(e) - e['size'][0] / 2 for e in wing if lx(e) > 0)):
            p = o + ux * xw + uz * zc
            q = p.copy(); q[1] = ceil + peak / 2
            rr = add(dict(building=b, level='L3'), 'draftstops', f'draftstop__b{b}', q, (2 * Z, peak, .5 * IN), r - 90, trust='plans')
            rr['heel'] = round(heel, 3)      # roof underside above the ceiling at the eaves (m), for the model
            q = p.copy(); q[1] = ceil + 26 * IN
            add(dict(building=b, level='EX'), 'attic_access', 'draftstop_door', q, (27 * IN, 50 * IN, 2.5 * IN), r - 90, trust='plans')


def breezeway_ceilings(E, add):
    """A ceiling under each walkway and landing deck panel over the first and second floor breezeway."""
    for b in sorted({e['building'] for e in E if e['category'] == 'roof_trusses'}):
        B = [e for e in E if e['building'] == b]
        r = collections.Counter(round(e['rot_y'], 3) for e in B if e['category'] == 'drywall').most_common(1)[0][0]
        ux, uz = axes(r); o = np.mean([e['center'] for e in B if e['category'] == 'drywall'], 0); lx = lambda e: (np.array(e['center']) - o) @ ux
        wing = [e for e in B if e['category'] == 'roof_trusses' and e['size'][0] > 8]
        lo = min(lx(e) + e['size'][0] / 2 for e in wing if lx(e) < 0); hi = max(lx(e) - e['size'][0] / 2 for e in wing if lx(e) > 0)
        top = next((e for e in B if e['category'] == 'soffit' and e['level'] == 'EX' and e['size'][2] > 12 and lo < lx(e) < hi), None)
        col, paint = (top['color'], top.get('paint_color')) if top else ('#d8d3c4', '#c2cdc5')
        for lv in ('L2', 'L3'):
            fr = [e for e in B if e['category'] == 'floor_framing' and e['level'] == lv and lo + .05 < lx(e) < hi - .05]
            decks = [e for e in fr if e['size'][1] < .05 and 'deck' in e.get('tags', [])]
            joists = [e for e in fr if e['size'][1] > .3]
            if not decks: continue
            jb = min(e['center'][1] - e['size'][1] / 2 for e in joists) if joists else min(e['center'][1] for e in decks) - .45
            for d in decks:
                q = np.array(d['center'], float); q[1] = jb - .008
                rr = add(dict(building=b, level='EX'), 'soffit', None, q, (d['size'][0], .016, d['size'][2]), d['rot_y'], trust='assumed')
                rr['color'] = col; rr['tags'] = ['breezeway ceiling', 'L1' if lv == 'L2' else 'L2']
                if paint: rr['paint_color'] = paint


# E2.4 of the construction set, a drawn sheet (E2.20, a scan, in the July set), read off the sheet: feet from the maintenance building's middle,
# x along the front (the doors' wall is -z), z toward the back. Inner wall faces at x = +-11.68, z = +-10.68 ft.
M_LIGHTS = {'M14': [(x, z) for z in (-8.48, -4.26, 0) for x in (-9.56, -4.8, 0, 4.7, 9.46)] + [(0, 4.24), (4.7, 4.24), (9.46, 4.24), (0, 8.5), (4.7, 8.5)] + [(-8.12, 4.74), (-8.12, 9.0)],
            'M15': [(x, z) for z in (-8.53, -4.27, 0, 4.27, 8.53) for x in (-9.49, -4.76, 0, 4.76, 9.49)]}
# (kind, x, z, inward normal (nx, nz), height in.)  kinds: r receptacle, s switch, b push button, wp weatherproof receptacle
M_DEVICES = {'M14': [('r', -11.68, -9.5, (1, 0), 48), ('r', -11.68, -8.9, (1, 0), 48), ('r', -11.68, -3.98, (1, 0), 48), ('r', -7.72, -10.68, (0, 1), 48),
                     ('r', 11.68, -6.0, (-1, 0), 48), ('r', 11.68, .72, (-1, 0), 48), ('r', 11.68, 1.5, (-1, 0), 48), ('r', 11.68, 5.98, (-1, 0), 48),
                     ('r', -.04, 10.68, (0, -1), 48), ('r', 7.1, 10.68, (0, -1), 48), ('r', 8.33, 9.5, (1, 0), 48), ('r', -3.98, 8.76, (1, 0), 48), ('r', -11.04, 3.08, (0, 1), 42),
                     ('s', .4, -10.68, (0, 1), 48), ('s', -4.42, 7.18, (-1, 0), 48), ('b', 3.12, -10.68, (0, 1), 48), ('wp', -5.38, -11.02, (0, -1), 18)],
             'M15': [('r', 7.78, -10.68, (0, 1), 48), ('r', -11.68, -6.02, (1, 0), 48), ('r', -11.68, .16, (1, 0), 48), ('r', -11.68, 1.55, (1, 0), 48),
                     ('r', -11.68, 6.93, (1, 0), 48), ('r', 11.68, -5.65, (-1, 0), 48), ('r', 11.68, -.02, (-1, 0), 48), ('r', 11.68, 5.9, (-1, 0), 48),
                     ('r', -7.93, 10.68, (0, -1), 48), ('r', .04, 10.68, (0, -1), 48), ('r', 8.04, 10.68, (0, -1), 48),
                     ('s', .07, -10.68, (0, 1), 48), ('b', -1.13, -10.68, (0, 1), 48), ('wp', 5.35, -11.02, (0, -1), 18)]}
M_OTHER = {'M14': dict(opener=(5.66, -6.42), a_light=.56, cams=[(7.6, 7.0, (-1, -1)), (-11.18, -11.3, (0, -1))], ef=(-9.28, 8.38),
                       panel=-6.6, nvr=-5.1, wh_disc=.38, jbox=-7.98),
           'M15': dict(opener=(-5.75, -6.45), a_light=-.58, cams=[(-11.2, 10.1, (1, -1)), (11.2, -11.3, (0, -1))])}
PLATE = dict(r=((.07, .114, .008), '#f2f2ef'), s=((.07, .114, .008), '#f2f2ef'), b=((.07, .114, .02), '#f2f2ef'), wp=((.12, .18, .07), '#8d9399'))


def ancillary_electrical(E, add):
    """E2.4 (E2.20 in the July set): maintenance building lights and devices, kiosk lights, Structure D's bike bay light and receptacle
    stub ups, and the golf cart bays at buildings 12 and 13."""
    FT = .3048; rec_of = lambda b, cat: next((e for e in E if e['building'] == b and e['category'] == cat), None)
    def put(base, cat, fixture, p, size, rot, **k):
        r = add(base, cat, fixture, p, size, rot, trust=k.pop('trust', 'plans'))
        r.update(k); return r
    for b in ('M14', 'M15'):
        P, S, D = rec_of(b, 'pavilion_structure'), rec_of(b, 'struct_slab'), rec_of(b, 'drywall')
        if not P: continue
        r = P['rot_y']; ux, uz = axes(r); c = np.array(P['center'], float); floor = S['center'][1] + S['size'][1] / 2
        ceil = D['center'][1] + D['size'][1] / 2 if D else floor + 2.74; base = dict(building=b, level='EX')
        at = lambda x, z, y: np.array([c[0], y, c[2]]) + ux * x * FT + uz * z * FT
        for x, z in M_LIGHTS[b]:
            put(base, 'struct_lights', 'can_light', at(x, z, ceil - .013), (.19, .026, .19), r, shape='cylinder', light={'type': 'L'})
        for kind, x, z, (nx, nz), h in M_DEVICES[b]:
            n = ux * nx + uz * nz; (sz, col) = PLATE[kind]
            rr = put(base, 'struct_electric', None, at(x, z, floor + h * IN) + n * sz[2] / 2, sz, rot_of(n), color=col)
        o = M_OTHER[b]
        put(base, 'struct_electric', None, at(*o['opener'], ceil - .03), (.12, .06, .12), r, color='#f2f2ef', tags=['garage door opener receptacle'])
        put(base, 'struct_lights', 'hf-4cd46e0f6041', at(o['a_light'], -11.02, floor + 78 * IN) - uz * .1, (.165, .235, .197), r, light={'type': 'A', 'dir': [0.0, -1.0]})
        for x, z, (nx, nz) in o['cams']:
            n = ux * nx + uz * nz; n = n / np.linalg.norm(n)
            put(base, 'struct_cctv', None, at(x, z, floor + 102 * IN) + n * .06, (.11, .1, .14), rot_of(n), color='#f4f4f2', tags=['camera'])
        if 'ef' in o:
            put(base, 'struct_hvac', 'exhaust_fan', at(*o['ef'], ceil - .008), (.279, .015, .279), r)
            put(base, 'struct_hvac', None, at(8.02, 9.7, floor + 60 * IN) - ux * .0125, (.09, .09, .025), rot_of(-ux), color='#fafaf7', tags=['thermostat AC-1'])
            put(base, 'struct_electric', None, at(8.33, 8.2, floor + 54 * IN) + ux * .05, (.15, .25, .1), rot_of(ux), color='#8d9399', tags=['60 A water heater disconnect, utility closet'])
            for z, sz, col, h, tag in ((o['panel'], (.36, .76, .1), '#b9bec2', 60, 'panel HP14'), (o['nvr'], (.3, .45, .15), '#3a3d40', 48, 'NVR and UPS'),
                                       (o['wh_disc'], (.15, .25, .1), '#8d9399', 54, '60 A water heater disconnect'), (o['jbox'], (.1, .1, .05), '#8d9399', 84, 'junction box')):
                put(base, 'struct_electric', None, at(-11.68, z, floor + h * IN) + ux * sz[2] / 2, sz, rot_of(ux), color=col, tags=[tag])
    for b, fr in (('A12', (-.24, .235)), ('A15', (-.24, .235)), ('C', None)):      # mail kiosks: type L lights under the roof
        S, R = rec_of(b, 'struct_slab'), rec_of(b, 'struct_roof')
        if not S or not R: continue
        ux, uz = axes(S['rot_y']); c = np.array(S['center'], float); y = R['center'][1] - R['size'][1] / 2 - .02
        xs = [f * S['size'][0] for f in fr] if fr else [-4.77, -2.43, .03]
        for x in xs:
            p = c + ux * x; p[1] = y; put(dict(building=b, level='EX'), 'struct_lights', 'can_light', p, (.19, .026, .19), S['rot_y'], shape='cylinder', light={'type': 'L'})
    # Structure D: the bike bay's light is a type L on a photocell; a receptacle stub up by each cart bay's post
    lights = [e for e in E if e['building'] == 'D' and e.get('fixture') == 'disk_light_M']
    bike = rec_of('D', 'bike_racks'); gate = rec_of('D', 'struct_gates'); P = rec_of('D', 'pavilion_structure')
    if lights and bike and P:
        ux, uz = axes(P['rot_y']); bk = np.array(bike['center'])
        end = min(lights, key=lambda e: np.linalg.norm(np.array(e['center']) - bk))
        end['fixture'] = 'can_light'; end['shape'] = 'cylinder'; end['size'] = [.19, .026, .19]; end['light'] = {'type': 'L'}; end['tags'] = ['photocell, dusk to dawn']
        toward = 1 if (bk - np.array(P['center'])) @ ux > 0 else -1
        back = -1 if (np.array(gate['center']) - np.array(P['center'])) @ uz > 0 else 1
        g = min(e['center'][1] - e['size'][1] / 2 for e in E if e['building'] == 'D' and e['category'] == 'struct_slab') + .11
        for e in lights:
            if e is end: continue
            p = np.array(e['center']) + ux * toward * 3.4 * FT + uz * back * 1.45 * FT; p[1] = g + .0635
            put(dict(building='D', level='EX'), 'struct_electric', None, p, (.114, .127, .064), P['rot_y'], color='#8d9399', tags=['receptacle stub up, 5 in. high at most (9/E3.1)'])
    # golf cart bays at buildings 12 and 13 (E2.20 plan 3): type M light and receptacle stub up in each of the 3 bays
    for b in ('12', '13'):
        A = [e for e in E if e['building'] == b and e['category'] == 'attached_structure']
        if not A: continue
        big = max(A, key=lambda e: e['size'][0] * e['size'][1] * e['size'][2]); ux, uz = axes(big['rot_y']); c = np.array(big['center'], float)
        W, Dp = big['size'][0], big['size'][2]
        wall = max(A, key=lambda e: e['size'][0] / max(e['size'][2], .01)); south = 1 if (np.array(wall['center']) - c) @ uz > 0 else -1
        roof = min(e['center'][1] - e['size'][1] / 2 for e in A if e['size'][1] < .5 and e['center'][1] > c[1]); grade = min(e['center'][1] - e['size'][1] / 2 for e in A)
        for k in (-1, 0, 1):
            p = c + ux * k * W / 3 + uz * south * (-Dp / 2 + 9.2 * FT); p[1] = roof - .03
            put(dict(building=b, level='L1'), 'electrical_devices', 'disk_light_M', p, (9 * IN, 2 * IN, 9 * IN), big['rot_y'], light={'type': 'M'})
            q = c + ux * (k * W / 3 + W / 6 - .3) + uz * south * (-Dp / 2 + 10.4 * FT); q[1] = grade + .1 + .0635
            put(dict(building=b, level='L1'), 'electrical_trim', None, q, (.114, .127, .064), big['rot_y'], color='#8d9399', tags=['receptacle stub up, 5 in. high at most (9/E3.1)'])


def base_shoe(E, add, out):
    """3/4 in. base shoe on the room side of the baseboard wherever the floor is vinyl plank (not carpet)."""
    floors = collections.defaultdict(list)
    for e in E:
        if e['category'] in ('floor_finish', 'carpet') and e.get('unit'): floors[e['unit']].append(e)
    def floor_at(u, p):
        for e in floors.get(u, ()):
            ux, uz = axes(e['rot_y']); d = p - np.array(e['center'])
            if abs(d @ ux) < e['size'][0] / 2 and abs(d @ uz) < e['size'][2] / 2: return e
        return None
    for b in [r for r in out if r['category'] == 'baseboard']:
        ux, uz = axes(b['rot_y']); c = np.array(b['center'], float)
        for sg in (1, -1):
            f = floor_at(b.get('unit'), c + uz * sg * .15)
            if f is None or f['category'] != 'floor_finish': continue
            top = f['center'][1] + f['size'][1] / 2
            q = c + uz * sg * (b['size'][2] / 2 + .0095); q[1] = top + .0095
            r = add(b, 'base_shoe', None, q, (b['size'][0], .019, .019), b['rot_y'], trust='plans', level=b['level'])
            r['color'] = PRIMED; r['paint_color'] = ALABASTER


def doorway_floors(E, add):
    """The floor runs through each interior doorway (arch.py stops each room's floor at its wall line, leaving the slab
    showing under the door). Same floor both sides: one piece across. Vinyl plank to carpet: plank to the wall centerline,
    carpet beyond, and a 1-1/2 in. carpet-to-hard-surface reducer on the seam under the closed door.
    Each piece takes the schedule links of the floor it continues (the reducer goes in with the carpet)."""
    floors = collections.defaultdict(list)
    for e in E:
        if e['category'] in ('floor_finish', 'carpet') and e.get('unit'): floors[(e['building'], e['level'])].append(e)
    def floor_at(k, p):
        for e in floors.get(k, ()):
            ux, uz = axes(e['rot_y']); d = p - np.array(e['center'])
            if abs(d @ ux) < e['size'][0] / 2 + .005 and abs(d @ uz) < e['size'][2] / 2 + .005: return e
        return None
    def edge(f, c, n):
        """Distance from c along n to the near edge of floor box f (f lies on the +n side)."""
        ux, uz = axes(f['rot_y']); d = np.array(f['center']) - c
        return d @ n - abs(f['size'][0] / 2 * (ux @ n)) - abs(f['size'][2] / 2 * (uz @ n))
    n = 0
    for fr in E:
        if fr['category'] != 'door_frames' or not fr.get('unit') or fr.get('fixture', '').endswith(('en', 'ep')): continue
        k = (fr['building'], fr['level']); c = np.array(fr['center'], float); ux, uz = axes(fr['rot_y'])
        w = fr['size'][0] - .12; D = fr['size'][2]; c[1] = fr['center'][1] - fr['size'][1] / 2
        side = {}
        for sg in (1, -1):
            p = c + uz * sg * (D / 2 + .1); f = floor_at(k, p)
            if f is None: continue
            side[sg] = (f, edge(f, c, uz * sg))
        if not side: continue
        if len(side) == 1:      # only one side has a floor (a closet with none): carry it to the wall centerline
            sg, (f, e0) = next(iter(side.items())); side[-sg] = (f, 0.0); pieces = [(f, sg, 0.0, e0)]
        else:
            (fa, ea), (fb, eb) = side[1], side[-1]
            if fa['category'] == fb['category']: pieces = [(fa, 1, -eb, ea)]
            else: pieces = [(fa, 1, 0.0, ea), (fb, -1, 0.0, eb)]
        for f, sg, a, b in pieces:      # a..b: distances from the centerline toward side sg
            if b - a < .003 or b - a > .5: continue
            t = f['size'][1]; q = c + uz * sg * (a + b) / 2; q[1] = f['center'][1]
            r = add(f, f['category'], None, q, (w, t, b - a), fr['rot_y'], trust='plans', level=f['level']); r['links'] = [dict(l) for l in f.get('links', [])]
            r['tags'] = ['doorway']; n += 1
        if len(side) == 2 and side[1][0]['category'] != side[-1][0]['category']:
            cp = side[1][0] if side[1][0]['category'] == 'carpet' else side[-1][0]
            top = max(s[0]['center'][1] + s[0]['size'][1] / 2 for s in side.values())
            q = c.copy(); q[1] = top - .006 + .013 / 2
            r = add(cp, 'floor_transitions', None, q, (w, .013, 1.5 * IN), fr['rot_y'], trust='assumed', level=cp['level'])
            r['links'] = [dict(l) for l in cp.get('links', [])]; r['color'] = '#8f7a63'; n += 1
    print('doorway floors and reducers:', n)


def grab_bars(E, add, by):
    """Blocking for future grab bars (A6.0-A6.2 "area to reinforce", 33 to 39 in.) behind and beside each toilet and along
    each tub and shower, in the wall framing; and the bars themselves in every bath (the schedule's Install Grab Bars;
    the owner confirms they are installed): 36 in. behind and 42 in. beside the toilet, 48 in. along the shower or tub back wall,
    34 in. up (ADA 604.5, 609.4; positions assumed)."""
    TYPE_A = {'713', '813'}
    framing = collections.defaultdict(list)
    for e in E:
        if e['category'] == 'wall_framing': framing[(e['building'], e['level'])].append(e)
    def links_of(base, p):
        fr = framing.get((base['building'], base['level']))
        if not fr: return []
        w = min(fr, key=lambda x: np.linalg.norm(np.array(x['center'])[[0, 2]] - p[[0, 2]]))
        return [dict(l) for l in w.get('links', []) if l.get('role') == 'build']
    def block(base, q, n, L, floor):
        q = q - n * (.016 + .019); q[1] = floor + 36 * IN
        r = add(base, 'grab_bar_blocking', None, q, (L, 6 * IN, 1.5 * IN), rot_of(n), trust='plans')
        r['color'] = '#c9a56b'; r['links'] = links_of(base, q)
    def bar(base, q, n, L, floor):
        q = q + n * 1.5 * IN; q[1] = floor + 34 * IN
        add(base, 'grab_bars', f'grab_bar_{int(L)}', q, ((L + 3) * IN, 3.2 * IN, 3.2 * IN), rot_of(n), trust='assumed')
    ufloor = {}
    for e in E:
        if e['category'] in ('floor_finish', 'carpet') and e.get('unit'): ufloor[e['unit']] = max(ufloor.get(e['unit'], -1e9), e['center'][1] + e['size'][1] / 2)
    for e in E:
        if e['category'] not in ('toilets', 'tubs_showers') or not e.get('unit'): continue
        W = Walls([x for x in by[(e['building'], e['level'])] if x['category'] == 'drywall'])
        c = np.array(e['center'], float); ux, uz = axes(e['rot_y']); floor = ufloor.get(e['unit'], c[1] - e['size'][1] / 2); a = True      # installed in every bath (Install Grab Bars; owner)
        p = c.copy(); p[1] = floor + 36 * IN
        if e['category'] == 'toilets':
            back = W.find(p - uz * .1, -uz, .8, ahead=True)
            if back:
                q, n = back; along = np.cross([0, 1, 0], n); along /= np.linalg.norm(along)
                block(e, q, n, 48 * IN, floor)
                side = None
                for sg in (1, -1):
                    h = W.find(p + uz * .1, along * sg, .7, ahead=True)
                    if h and (side is None or (h[0] - p) @ (along * sg) < (side[0] - p) @ (along * side[2])): side = (h[0], h[1], sg)
                if side:
                    sq = side[0] + n * (12 * IN + 27 * IN - ((side[0] - q) @ n))
                    block(e, sq, side[1], 54 * IN, floor)
                    if a:
                        bar(e, q - along * side[2] * 6 * IN, n, 36, floor); bar(e, side[0] + n * (33 * IN - ((side[0] - q) @ n)), side[1], 42, floor)
                elif a: bar(e, q, n, 36, floor)
        else:
            w, d = e['size'][0], e['size'][2]
            q = c - uz * d / 2; block(e, q, uz, w, floor)
            for sg in (1, -1): block(e, c + ux * sg * w / 2, -ux * sg, d, floor)
            if a: bar(e, q, uz, 48, floor)


def foundation_prep(E, add):
    """The concrete crew's steps before each pour, on their own schedule tasks: footing trenches (from Dig Footings until
    the footings are placed), footing rebar (two #5 bars, Install Rebar for Footings), termite treatment on the gravel
    (until the vapor barrier is down), slab edge forms (Install Slab Edge Forms / Set Form Board until the pour) and the
    6x6 wire mesh (Reinforcing Wire Mesh), for the building slab and the breezeway slab."""
    acts = collections.defaultdict(list)
    for a in ACTS:
        if a.get('building'): acts[a['building']].append(a)
    def find(b, pat, k=0):
        m = sorted((a for a in acts.get(b, ()) if re.search(pat, a['name'], re.I)), key=lambda a: a['start'])
        return m[k] if len(m) > k else None
    def link(r, *A, seq=0.0):
        r['links'] = [{'uid': a['uid'], 'role': 'build', 'seq': seq} for a in A if a]
    for b in sorted({e['building'] for e in E if e['category'] == 'footing'}):
        F = [e for e in E if e['building'] == b and e['category'] == 'footing']
        dig, rebar, place = find(b, r'^dig footings'), find(b, r'^install rebar for footings'), find(b, r'^place footings')
        pad = next((e for e in E if e['building'] == b and e['category'] == 'building_pad'), None)
        top = pad['center'][1] + pad['size'][1] / 2 if pad else max(e['center'][1] + e['size'][1] / 2 for e in F)
        for i, e in enumerate(F):
            s = list(e['size']); k = 0 if s[0] > s[2] else 2; o = 2 - k; bot = e['center'][1] - s[1] / 2
            q = np.array(e['center'], float); q[1] = (bot + top) / 2 + .002; sz = list(s); sz[o] += .1; sz[k] += .05; sz[1] = top - bot + .004
            r = add(e, 'footing_trench', None, q, sz, e['rot_y'], trust='plans'); r['color'] = '#5a4a38'; r['temporary'] = True
            link(r, dig, place, seq=round(i / len(F), 4))
            ux, uz = axes(e['rot_y']); w = (uz if k == 0 else ux)
            for sg in (1, -1):
                p = np.array(e['center'], float) + w * sg * (s[o] / 2 - 3 * IN); p[1] = bot + 3 * IN
                bs = [.016, .016, .016]; bs[k] = s[k] - .1
                r = add(e, 'footing_rebar', None, p, bs, e['rot_y'], trust='plans'); r['color'] = '#7a4a2e'; link(r, rebar, seq=round(i / len(F), 4))
        for cat, pour, forms, k in (('slab', r'^pour the slab', r'^install slab edge forms', 0), ('patio_slab', r'^pour the breezeway slab', r'^set form board', 1)):
            T = [e for e in E if e['building'] == b and e['category'] == cat]
            if not T: continue
            pa, fa = find(b, pour), find(b, forms)
            term, vb, mesh = find(b, r'^termite treatment$', k), find(b, r'^vapor barrier', k), find(b, r'^reinforcing wire mesh', k)
            r0 = T[0]['rot_y']; ux, uz = axes(r0); o = np.mean([e['center'] for e in T], 0)
            rects = []
            for e in T:
                d = np.array(e['center']) - o; rects.append((d @ ux - e['size'][0] / 2, d @ uz - e['size'][2] / 2, d @ ux + e['size'][0] / 2, d @ uz + e['size'][2] / 2, e))
            others = [x for x in E if x['building'] == b and x['category'] in (('slab',) if cat == 'patio_slab' else ())]
            def covered(x, z):
                if any(a0 - .02 < x < a1 + .02 and b0 - .02 < z < b1 + .02 for a0, b0, a1, b1, _ in rects): return True
                for s in others:
                    d = np.array(s['center']) - o
                    if abs(d @ ux - x) < s['size'][0] / 2 + .05 and abs(d @ uz - z) < s['size'][2] / 2 + .05: return True
                return False
            for i, (a0, b0, a1, b1, e) in enumerate(rects):
                top_s, bot_s = e['center'][1] + e['size'][1] / 2, e['center'][1] - e['size'][1] / 2
                q = np.array(e['center'], float); q[1] = bot_s + .045
                r = add(e, 'wire_mesh', f'wire_mesh__{int(round(e["size"][0] / IN))}x{int(round(e["size"][2] / IN))}', q, (e['size'][0], .02, e['size'][2]), e['rot_y'], trust='plans')
                link(r, mesh, seq=round(i / len(rects), 4))
                q = np.array(e['center'], float); q[1] = bot_s - .004
                r = add(e, 'termite_treatment', None, q, (e['size'][0], .004, e['size'][2]), e['rot_y'], trust='plans'); r['color'] = '#8fa35a'; r['temporary'] = True
                link(r, term, vb, seq=0.0)
                for (x0, z0, x1, z1, nx, nz) in ((a0, b0, a1, b0, 0, -1), (a0, b1, a1, b1, 0, 1), (a0, b0, a0, b1, -1, 0), (a1, b0, a1, b1, 1, 0)):
                    mx, mz = (x0 + x1) / 2, (z0 + z1) / 2
                    if covered(mx + nx * .06, mz + nz * .06): continue
                    L = max(x1 - x0, z1 - z0); p = o + ux * (mx + nx * .02) + uz * (mz + nz * .02); p[1] = top_s - .3 / 2 + .02
                    r = add(e, 'slab_forms', None, p, (L, .3, .038) if nz else (.038, .3, L), r0, trust='plans'); r['color'] = '#b08850'; r['temporary'] = True
                    link(r, fa, pa, seq=round(i / len(rects), 4))


# Deliveries: what the material looks like on site, and the task that uses it up (the pallet stays until that task is done).
DELIVERY = [(r'framing package', 'pallet_lumber', (4.9, 1.2, 1.2), r'^install framing'), (r'roof truss', 'pallet_lumber', (9.0, 1.5, 2.4), r'^install roof trusses'),
            (r'pre ?rock', 'pallet_drywall', (3.66, .6, 1.22), r'^install prerock'), (r'sheetrock', 'pallet_drywall', (3.66, .6, 1.22), r'^hang drywall'),
            (r'hat channel', 'pallet_steel', (3.0, .3, .6), r'^install hat channel'), (r'flashing|sheet metal', 'pallet_steel', (3.0, .3, .6), r'flashing'),
            (r'rebar', 'pallet_rebar', (6.0, .3, .6), r'^install rebar'), (r'shingle', 'pallet_shingles', (1.22, 1.0, 1.02), r'^roofing|shingle'),
            (r'windows', 'pallet_crates', (2.4, 1.6, 1.0), r'^installation of windows'), (r'exterior unit doors', 'pallet_crates', (2.4, 1.3, 1.0), r'exterior unit doors'),
            (r'interior doors', 'pallet_crates', (2.4, 1.3, 1.0), r'interior doors'), (r'fire riser door', 'pallet_crates', (2.4, 1.3, 1.0), r'riser door'),
            (r'cabinets', 'pallet_boxes', (2.4, 1.2, 1.2), r'^installation of cabinets$'), (r'simpson', 'pallet_boxes', (1.22, 1.0, 1.02), r'simpson hardware'),
            (r'temp locks', 'pallet_boxes', (1.22, .6, 1.02), r'temp locks'), (r'door hardware', 'pallet_boxes', (1.22, .8, 1.02), r'door handsets'),
            (r'electronic locks', 'pallet_boxes', (1.22, .6, 1.02), r'electronic locks'), (r'bathroom accessories', 'pallet_boxes', (1.22, .8, 1.02), r'towel bar|paper holder'),
            (r'wire shelving', 'pallet_boxes', (1.22, 1.0, 1.02), r'wire shelving'), (r'window blinds', 'pallet_boxes', (1.22, .8, 1.02), r'window blinds'),
            (r'grab bars', 'pallet_boxes', (1.22, .6, 1.02), r'grab bars'), (r'fire extinguisher', 'pallet_boxes', (1.22, .6, 1.02), r'fire extinguisher')]
MARK = {'inspect': ('inspections', 'marker_inspection'), 'clean': ('cleaning', 'marker_clean'), 'punch': ('punch_lists', 'marker_punch')}
# Schedule lines that are copy-paste errors (owner, 2026-12-17): no marker.
SKIP_MARK = re.compile(r'owner verification of cctv', re.I)


def ground_at(x, z):
    """The finished grade (meta.terrain) at a plan point, bilinear."""
    T = META.get('terrain')
    if not T: return 0.0
    H, nx, nz, c = T['heights_m'], T['nx'], T['nz'], T['cell_m']; x0, z0 = T['origin_m']
    u = min(max((x - x0) / c, 0), nx - 1.001); v = min(max((z - z0) / c, 0), nz - 1.001); j, i = int(u), int(v); u -= j; v -= i
    h = lambda a, b: H[a * nx + b]
    return (h(i, j) * (1 - u) + h(i, j + 1) * u) * (1 - v) + (h(i + 1, j) * (1 - u) + h(i + 1, j + 1) * u) * v


def schedule_markers(E, add):
    """The schedule's tasks with nothing to build, shown on the site on their dates: each material delivery as its
    pallet or crate in a staging row beside the building (from the delivery until the task that uses it is done);
    inspections and meetings (yellow), cleans (blue) and punch lists (orange) as a marker in that floor's breezeway,
    or by the building for site and exterior tasks, while the task runs."""
    by = collections.defaultdict(list)
    for e in E: by[e['building']].append(e)
    frame = {}
    for b, B in by.items():
        D = [e for e in B if e['category'] == 'drywall']
        P = D or [e for e in B if e['category'] in ('pavilion_structure', 'struct_slab')]
        if not P: continue
        r = collections.Counter(round(e['rot_y'], 3) for e in P).most_common(1)[0][0]; ux, uz = axes(r)
        o = np.mean([e['center'] for e in P], 0); xs = [(np.array(e['center']) - o) @ ux for e in P]; zs = [(np.array(e['center']) - o) @ uz for e in P]
        half = [max(e['size'][0], e['size'][2]) / 2 for e in P] if not D else [0] * len(P)
        frame[b] = (r, ux, uz, o, min(x - h for x, h in zip(xs, half)), max(x + h for x, h in zip(xs, half)), min(z - h for z, h in zip(zs, half)), max(z + h for z, h in zip(zs, half)))
    floors = {}
    for a in META.get('apartments', []): floors[(a['building'], a['level'])] = min(floors.get((a['building'], a['level']), 1e9), a['floor_m'])
    acts = collections.defaultdict(list)
    for a in ACTS:
        if a.get('building'): acts[a['building']].append(a)
    # deliveries: a slot in the staging row for as long as the material sits there
    slots = collections.defaultdict(list)      # building -> [busy until]
    for a in sorted((a for a in ACTS if a.get('task_type') == 'deliver' and a.get('building') in frame), key=lambda a: a['start']):
        b = a['building']; what = next((d for d in DELIVERY if re.search(d[0], a['name'], re.I)), None)
        if not what: continue
        _, fixture, size, use = what
        same = [x for x in acts[b] if re.search(use, x['name'], re.I) and x['finish'] >= a['start'] and (a.get('zone') != 'FLOOR' or x.get('floor') == a.get('floor'))]
        user = min(same, key=lambda x: x['finish']) if same else None
        until = user['finish'] if user else a['finish']
        busy = slots[b]; k = next((i for i, t in enumerate(busy) if t < a['start']), None)
        if k is None: busy.append(until); k = len(busy) - 1
        else: busy[k] = until
        r, ux, uz, o, x0, x1, z0, z1 = frame[b]; per = max(1, int((x1 - x0) // 5.5))
        p = o + ux * (x0 + 2.75 + (k % per) * 5.5) + uz * (z0 - 3.5 - (k // per % 3) * 3.0)
        p[1] = ground_at(p[0], p[2]) + size[1] / 2
        rr = add(dict(building=b, level='EX'), 'deliveries', fixture, p, size, r, trust='assumed', temporary=True, label=a['name'])
        rr['links'] = [{'uid': a['uid'], 'role': 'build', 'seq': 0.0}] + ([{'uid': user['uid'], 'role': 'build', 'seq': 0.0}] if user else [])
    # inspections, cleans and punch lists
    count = collections.Counter()
    for a in sorted((a for a in ACTS if a.get('task_type') in MARK and a.get('building') in frame and not SKIP_MARK.search(a.get('name', ''))), key=lambda a: a['start']):
        b = a['building']; cat, fixture = MARK[a['task_type']]; r, ux, uz, o, x0, x1, z0, z1 = frame[b]
        k = count[(b, a.get('floor'), cat, a['start'][:10])]; count[(b, a.get('floor'), cat, a['start'][:10])] += 1
        dz = {'inspections': -2.0, 'cleaning': 0.0, 'punch_lists': 2.0}[cat]; dx = (k % 4 - 1.5) * .5
        lv = f"L{a.get('floor')}" if a.get('zone') == 'FLOOR' and a.get('floor') else None
        if lv and (b, lv) in floors:
            p = o + ux * dx + uz * dz; p[1] = floors[(b, lv)] + .65
        else:
            p = o + ux * ((x0 + x1) / 2 + dz * 2 + dx) + uz * (z1 + 2.5); p[1] = ground_at(p[0], p[2]) + .65
        rr = add(dict(building=b, level=lv or 'EX'), cat, fixture, p, (.46, 1.3, .1), r, trust='plans', temporary=True, label=a['name'])
        rr['links'] = [{'uid': a['uid'], 'role': 'build', 'seq': 0.0}]


def sign(add):
    c = np.array(SIGN['center'], float); r = SIGN['rot']; ux, uz = axes(r); base = dict(building='SITE', level='EX')
    q = c.copy(); q[1] += 53 * IN / 2
    add(base, 'project_sign', 'project_sign', q, (82 * IN, 53 * IN, 6.5 * IN), r, trust='plans')
    for s in (1, -1):      # a bullet light on a stake 3 ft in front of each face, aimed at its middle
        q = c + uz * s * 36 * IN; q[1] += 10 * IN / 2
        add(base, 'project_sign', 'bullet_light_S', q, (5 * IN, 10 * IN, 9 * IN), r + (180 if s > 0 else 0), trust='assumed')


def paint_trim(E, acts):
    """Doors and frames: primed until Paint Trim & Doors, then Alabaster (the baseboard and shoe get it by rule)."""
    tasks = {(a.get('building'), f"L{a.get('floor')}"): a for a in acts if a['name'].lower().startswith('paint trim & doors')}
    for e in E:
        if e['category'] not in ('interior_doors', 'door_frames'): continue
        e['links'] = [l for l in e.get('links', []) if not l.get('trim_paint')]
        if e.get('fixture', '').endswith(('en', 'ep')): continue      # entry frames carry the exterior trim colors
        a = tasks.get((e['building'], e['level']))
        if not a: continue
        e['color'] = PRIMED; e['paint_color'] = ALABASTER
        e['links'].append({'uid': a['uid'], 'role': 'finish', 'state': 'painted', 'color': ALABASTER, 'trim_paint': True})


def unit_devices(E):
    """Names the models for in-unit devices that were plain boxes (models: blender/devices.py).
    Wall plates are told apart by size and mounting height (mep.py makes them all the same box): outlets at 18 and
    42 in. (washer), switches at 48 in. (44 in. in ADA units), bath outlets at 44 in. near a toilet or lavatory (GFCI),
    counter outlets 44 in. on a deeper box (GFCI). Safe to run again: sizes and turns are set, never toggled."""
    IN = .0254; floor = collections.defaultdict(list)
    for r in E:
        if r['category'] in ('floor_finish', 'carpet') and r.get('unit'): floor[(r['building'], r['level'])].append(r['center'][1] + r['size'][1] / 2)
    floor = {k: float(np.median(v)) for k, v in floor.items()}
    wet = collections.defaultdict(list)
    for r in E:
        if r['category'] in ('toilets', 'plumbing_fixtures', 'tubs_showers') and r.get('unit'): wet[(r['building'], r['level'], r['unit'])].append(np.array(r['center']))
    walls = [r for r in E if r['category'] == 'drywall' and r['shape'] == 'box']
    from scipy.spatial import cKDTree
    WT = cKDTree(np.array([[r['center'][0], r['center'][2]] for r in walls]))
    def axes(rot):
        a = math.radians(rot); return np.array([math.cos(a), 0, -math.sin(a)]), np.array([math.sin(a), 0, math.cos(a)])
    def wall_normal(p, reach=.12):
        """Outward normal of the drywall face p sits on, or None."""
        for i in WT.query_ball_point([p[0], p[2]], 4.0):
            w = walls[i]; lx, lz = axes(w['rot_y']); d = p - np.array(w['center']); s = w['size']
            u, h, v = d @ lx, d[1], d @ lz
            if abs(h) > s[1] / 2: continue
            if s[0] >= s[2] and abs(u) < s[0] / 2 + .02 and s[2] / 2 - .02 < abs(v) < s[2] / 2 + reach: return lz * np.sign(v)
            if s[0] < s[2] and abs(v) < s[2] / 2 + .02 and s[0] / 2 - .02 < abs(u) < s[0] / 2 + reach: return lx * np.sign(u)
        return None
    def face_out(r, n):
        """Turns r so its local +z is n (keeps its center)."""
        r['rot_y'] = rot_of(n)
    def set_depth(r, t_new):
        """Keeps the back on the wall while the depth changes (local +z is outward)."""
        _, lz = axes(r['rot_y']); c = np.array(r['center']); t = r['size'][2]
        r['center'] = [round(float(x), 4) for x in c + lz * (t_new - t) / 2]; r['size'] = [r['size'][0], r['size'][1], t_new]
    n = collections.Counter(); bld = collections.defaultdict(list)
    for r in E:
        if r['category'] == 'drywall': bld[r['building']].append(r['center'])
    bc = {b: np.mean(v, 0) for b, v in bld.items()}
    for r in E:
        c = r['category']; f = r.get('fixture') or ''
        if f and not f.startswith('dev_'): continue
        sz = tuple(round(v, 3) for v in r['size']); fl = floor.get((r['building'], r['level']))
        h = round((r['center'][1] - fl) / IN) if fl is not None else None; name = None
        if c == 'electrical_trim' and r['shape'] == 'box':
            w, tall, t = sz
            if (w, tall) == (.07, .114):
                if t >= .05: name = 'dev_inuse'
                elif f == 'dev_gfci': name = f      # named by an earlier run, before plates_on_tile.py made it as thin as the others
                elif t >= .02: name = 'dev_gfci'
                elif h is not None and h <= 43: name = 'dev_duplex'
                elif h is not None and h <= 45:
                    p = np.array(r['center']); near = [q for q in wet.get((r['building'], r['level'], r.get('unit')), []) if np.hypot(*(q - p)[[0, 2]]) < 2.2]
                    name = 'dev_gfci' if near else 'dev_toggle'
                else: name = 'dev_toggle'
            elif (w, tall) == (.09, .13): name = 'dev_inuse'
            elif (w, tall) == (.12, .114): name = 'dev_tv'
            elif (w, tall) == (.13, .22): name = 'dev_disconnect'
            elif (w, tall) == (.36, .76): name = 'dev_load_center'
            elif (w, tall) == (.19, .62): name = 'dev_media_panel'
        elif c == 'fire_alarm_devices':
            name = 'dev_smoke' if r['shape'] == 'cylinder' or sz == (.14, .04, .14) else 'dev_horn' if sz[:2] == (.13, .13) else None
            if name == 'dev_smoke': r['shape'] = 'box'
        elif c == 'hvac_equipment' and r['shape'] == 'box':
            if sz in ((.09, .09, .025), (.13, .098, .036)):
                name = 'dev_thermostat'; r['size'] = [.13, .098, r['size'][2]]; set_depth(r, .036)
            elif sz in ((.08, .16, .16), (.16, .16, .08)):
                name = 'dev_wall_cap'
                if sz[0] < sz[2]: r['size'] = [.16, .16, .08]
                out = np.array(r['center']) - bc[r['building']]; out[1] = 0
                lx = np.array([1.0, 0, 0]) if abs(out[0]) > abs(out[2]) else np.array([0, 0, 1.0])
                face_out(r, lx * np.sign(out @ lx))
            elif sz == (.512, 1.143, .408):
                name = 'dev_air_handler'
                p = np.array(r['center'])      # the front faces the closet's cabinet door and return panel, just in front of it
                fr = sorted((q for q in E if q['category'] == 'cabinets' and q['building'] == r['building'] and q['level'] == r['level'] and (q.get('fixture') or '').startswith('hf')),
                            key=lambda q: np.hypot(*(np.array(q['center']) - p)[[0, 2]]))
                if fr and np.hypot(*(np.array(fr[0]['center']) - p)[[0, 2]]) < 1.5:
                    d = np.array(fr[0]['center']) - p; d[1] = 0
                    _, lz = axes(r['rot_y']); lx, _ = axes(r['rot_y'])
                    face_out(r, (lz if abs(d @ lz) >= abs(d @ lx) else lx) * (np.sign(d @ (lz if abs(d @ lz) >= abs(d @ lx) else lx)) or 1))
        elif c == 'struct_cctv':
            name = 'dev_camera'      # E2.20's aim is already the record's +z (ancillary_electrical)
        elif c == 'mirrors':
            nn = wall_normal(np.array(r['center']), .1)
            if nn is not None: face_out(r, nn)
            name = 'dev_mirror'
            if r['size'][2] < .0125: set_depth(r, .0127)
        if name:
            if name in ('dev_air_handler', 'dev_mirror'): name += '__' + '%dx%d' % (round(r['size'][0] / IN), round(r['size'][1] / IN))
            r['fixture'] = name; r.pop('color', None); r['assumed_model'] = True; n[name.split('__')[0]] += 1
    print('unit devices:', dict(n))


def main(elements_path, sched_path, rules_path):
    J = json.load(open(elements_path)); E = [e for e in J['elements'] if not e.get('finishout')]
    S = json.load(open(sched_path)); LE.classify_activities(S['activities'], LE.load_rules(rules_path)); ACTS[:] = S['activities']; META.clear(); META.update(J.get('meta') or {})
    new = build(E)
    keep = {id(r): r['links'] for r in new if r['links']}      # records linked here keep their own links
    LE.link([r for r in new if id(r) not in keep], S['activities'])
    paint_trim(E, S['activities'])
    unit_devices(E + new)      # the cameras are finish-out records
    print('plates moved onto the tile:', len(plates_on_tile.apply(E + new)))
    J['elements'] = E + new; json.dump(J, open(elements_path, 'w')); json.dump(S, open(sched_path, 'w'), indent=1)
    cp = elements_path.replace('elements.json', 'categories.json'); C = json.load(open(cp))
    for k, (lab, grp, col) in NEW_CATS.items(): C.setdefault(k, dict(label=lab, group=grp, color=col, skin=False, quiet=False))
    json.dump(C, open(cp, 'w'), indent=1)
    cnt = collections.Counter(r['category'] for r in new); unl = collections.Counter(r['category'] for r in new if not r['links'])
    print('finish-out records:', dict(cnt)); print('without a schedule link:', dict(unl))


if __name__ == '__main__':
    main(*sys.argv[1:4])
