"""Names the door, door frame and entry door models each record is drawn with (fine-detail models,
Pipeline/blender/doors.py builds them). Run on the records just before they are written (build_model.py), or on
an existing JobData/data/elements.json:  py -3.12 door_hardware.py <elements.json>

Hardware from the door schedule notes (A5.5 of every building): first floor units have lever sets, second and third
floor units knob sets, on the unit entry doors (notes 1.2, 1.3) and the interior doors (notes 4.1, 4.2).
Each leaf and frame model is made at its own size (inches), so stiles, casings and hardware keep their real sizes.
Entry door frames have the breezeway trim on the outside: the leaf swings into the apartment, so the outside is the
frame's side away from the open leaf ('p' when that is the frame's +z, 'n' when -z).

First floor interior doors (d3 passage, d4 closet) are 8'-0" with an 8'-2 3/4" header (door schedule, A5.5); the
walls are built with one door height per floor (arch.py), so first_floor_8ft() raises the first floor's interior
leaves, their frames, the header framing and the gypsum board over them to that height. The unit entry doors
stay 6'-8" (d1)."""
import json, math, sys

IN = .0254


def inches(v): return int(round(v / IN))


def first_floor_8ft(R, h=96 * IN, head=98.75 * IN, old=2.032):
    """Raises the first floor interior doors from 6'-8" to 8'-0" (door schedule d3, d4). Returns the doors raised."""
    frames = {r.get('host_id'): r for r in R if r['category'] == 'door_frames'}
    walls = [r for r in R if r['level'] == 'L1' and r['category'] in ('wall_framing', 'drywall')]
    n = 0
    for d in R:
        if d['category'] != 'interior_doors' or d['level'] != 'L1' or abs(d['size'][1] - (old - .012)) > .01: continue
        z0 = d['center'][1] - d['size'][1] / 2 - .006
        d['size'][1] = round(h - .012, 4); d['center'][1] = round(z0 + h / 2 + .006, 4)
        d['tags'] = [t for t in d.get('tags', []) if 'assumed' not in t] + ['8\'-0" (door schedule d3, d4)']
        fr = frames.get(d['id'])
        if fr is None: continue
        fr['size'][1] = round(h + .06, 4); fr['center'][1] = round(z0 + (h + .06) / 2, 4)
        a = math.radians(fr['rot_y']); ux, uz = (math.cos(a), -math.sin(a)), (math.sin(a), math.cos(a))
        for w in walls:      # the header and the board over the opening, in the frame's wall
            dx, dz = w['center'][0] - fr['center'][0], w['center'][2] - fr['center'][2]
            if abs(dx * uz[0] + dz * uz[1]) > fr['size'][2] / 2 + .05 or abs(dx * ux[0] + dz * ux[1]) > fr['size'][0] / 2: continue
            bot, top = w['center'][1] - w['size'][1] / 2, w['center'][1] + w['size'][1] / 2
            want = z0 + (head if w['category'] == 'wall_framing' else h)
            if abs(bot - (z0 + old + (.03 if w['category'] == 'wall_framing' else 0))) < .04 and top > want + .02:
                w['size'][1] = round(top - want, 4); w['center'][1] = round((top + want) / 2, 4)
        n += 1
    return n


def apply(R):
    byid = {r['id']: r for r in R}; n = first_floor_8ft(R)
    for r in R:
        cat = r['category']; hw = 'l' if r['level'] == 'L1' else 'k'
        if cat == 'interior_doors':
            r['fixture'] = f"interior_door__{inches(r['size'][0])}x{inches(r['size'][1])}{hw}"; n += 1
        elif cat == 'ext_unit_doors':
            f = r.get('fixture') or 'entry_door'
            base = 'entry_door__' + f.split('__')[1].split('_')[0] if '__' in f else f
            r['fixture'] = f"{base}_{inches(r['size'][0])}x{inches(r['size'][1])}{hw}"; n += 1
        elif cat == 'door_frames':
            leaf = byid.get(r.get('host_id'))
            k = f"door_frame__{inches(r['size'][0])}x{inches(r['size'][1])}"
            if leaf is not None and leaf['category'] == 'ext_unit_doors':
                a = math.radians(r['rot_y']); z = (math.sin(a), math.cos(a))
                d = (leaf['center'][0] - r['center'][0]) * z[0] + (leaf['center'][2] - r['center'][2]) * z[1]
                k += 'en' if d > 0 else 'ep'
            r['fixture'] = k; n += 1
    return n


if __name__ == '__main__':
    p = sys.argv[1]; J = json.load(open(p)); n = apply(J['elements'])      # running it twice changes nothing more
    json.dump(J, open(p, 'w')); print('door models named on', n, 'records')
