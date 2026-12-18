"""Which texture goes on which category: JobData/assets/surfaces.json (read when the simulator starts; no rebuild needed).
cm: size of one tile; amount: how much of the texture's color shows (the plan color stays the base); bump: relief in cm;
rough: roughness; swap: turn the pattern a quarter on walls (2: also on floors); rand: shift it from piece to piece.
"""
import glob, json, os
import numpy as np
from PIL import Image
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); T = {}
for f in sorted(glob.glob(os.path.join(R, 'Textures_v2', 'T_*.png'))):
    c = np.asarray(Image.open(f).convert('RGB'), float) / 255; T[os.path.basename(f)[2:-4]] = np.round(np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4).reshape(-1, 3).mean(0), 4).tolist()
s = lambda tex, cm, amount, bump, rough, swap=0, rand=0, spec=.5: dict(tex=tex, cm=cm, amount=amount, bump=bump, rough=rough, swap=swap, rand=rand, spec=spec)
conc, broom, wood, osb, asphalt = s('concrete', 250, .45, .15, .85), s('broom', 200, .5, .12, .9), s('lumber', 61, .9, .03, .75, 1, 1, .3), s('osb', 120, .9, .06, .8, 0, 0, .3), s('asphalt', 180, .8, .35, .92, spec=.3)
S = dict(stucco=s('stucco', 120, .6, .35, .95, spec=.2), drywall=s('drywall', 90, .25, .012, .9, spec=.25), slab=conc, gypcrete=conc, footing=conc, struct_footing=conc, struct_slab=broom, patio_slab=broom, sidewalks=broom, condenser_pad=broom,
         paving=asphalt, existing_paving=s('asphalt_old', 300, .8, .4, .95, spec=.3), gravel_parking=s('gravel', 150, .9, .9, .95, spec=.2), yard_gravel=s('gravel', 150, .9, .9, .95, spec=.2), sub_base=s('gravel', 200, .8, .9, .95, spec=.2), building_pad=s('dirt', 300, .8, .6, .95, spec=.1),
         roofing=s('shingles', 114.3, 1, .45, .95, spec=.15), struct_roof=s('shingles', 114.3, 1, .45, .95, spec=.15), countertops=s('granite', 122, 1, 0, .12), backsplash=s('tile', 30.48, .9, .12, .55), floor_finish=s('plank', 121.92, 1, .04, .38, spec=.45), carpet=s('carpet', 40.6, .9, .35, 1, spec=.05),
         wall_framing=wood, floor_framing=wood, roof_trusses=wood, stairs=s('brushed', 60, .3, 0, .5), balcony=wood, pavilion_structure=wood, yard_fence=wood, struct_gates=wood, attached_structure=wood, roof_decking=osb, struct_roof_deck=osb,
         mulch=s('pinestraw', 76, 1, 1.2, .95, spec=.1), existing_lawn=s('grass', 61, .8, 1, .95, spec=.15), siding=s('lumber', 91, .12, .02, .6, 0, 1, .4), exterior_trim=s('lumber', 91, .08, .01, .55, 0, 1, .4))
json.dump(dict(textures=T, surfaces=S), open(os.path.join(R, 'JobData', 'assets', 'surfaces.json'), 'w'), indent=1); print(T['dirt'], T['grass'])
