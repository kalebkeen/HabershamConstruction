"""Config/drainage.json: the storm inlets of sheets C300 and C310 for the rain in the viewer. Run: py -3.12 make_drainage.py"""
import json
from site_mep import STORM, F, DATUM, ins, height
n = lambda s, d: 1.486 / .013 * (3.14159 * (d / 2) ** 2) * (d / 4) ** (2 / 3) * (s / 100) ** .5      # Manning, full pipe
J = dict(source='C300 and C310 of 07.24.26', note='3 x 3 ft grates, taken as 8 ft of open edge; 18 in concrete pipe running full. The existing system past the two tie-ins is not limited here.', inlets=[], outfalls=[], pond_outlet=dict(x=0, z=0, openings=[]), installed_by=[107], curb_openings=[], flumes=[])
name = {(x, y): k for k, x, y, *_ in STORM}
for k, x, y, top, to, i1, i0, s, L in STORM:
    t = name.get(to) or f'Existing inlet at {k}'
    if to not in name: J['outfalls'].append(dict(name=t, x=round(to[0] * F, 2), z=round(-to[1] * F, 2)))
    J['inlets'].append(dict(name=k, rim_ft=top, x=round(x * F, 2), z=round(-y * F, 2), openings=[dict(sill_ft=top, width_ft=8., height_ft=.25, on='grate')], to=t, pipe=f'18 in RCP at {s}%', pipe_cfs=round(n(s, 1.5), 1)))
J['outfalls'].append(dict(name='Existing storm system', x=-165., z=-60.))
for k, (p, r) in enumerate(q for q in ins('SDCB') if abs(q[0][0]) < 222 and abs(q[0][1]) < 60):      # the surveyed catch basins in the streets: their pipes are not in the set
    J['inlets'].append(dict(name=f'Existing catch basin {k + 1}', rim_ft=round(float(height(*p)) / F + DATUM, 2), x=round(p[0], 2), z=round(-p[1], 2), openings=[dict(sill_ft=round(float(height(*p)) / F + DATUM - .1, 2), width_ft=6., height_ft=.33, on='grate')], to='Existing storm system', pipe='size not in the set: 8 cfs assumed', pipe_cfs=8.))
json.dump(J, open('../Config/drainage.json', 'w'), indent=1); print(json.dumps(J)[:900])
