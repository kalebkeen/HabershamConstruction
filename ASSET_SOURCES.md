# Where the v2 models and textures come from

## Models
Every model in `Models_v2` was built for this project. No downloaded model is in the simulator.
A search found no free model of the submitted appliances, fixtures or plant varieties.

| Folder | What | Based on |
|---|---|---|
| Appliances | Frigidaire FFTR1821TS, FFEF3016VS, FFMV1846VS, FFCD2413US; Amana NTW4516FW, NED4655EW; accessible units: FFBD2420US, FFEG3051VS type, Electrolux 317 washer and dryer, Broan F403004 | Phase 1 appliance submittals |
| Bath and kitchen fixtures | ProFlo PF1501WH and PF1503WH toilets, Sterling 71340122, 72480100 and 62070115, Pfister faucets and shower trim, Bradford White RE240L6 | Phase 2 fixture submittal, Nov 4, 2026 |
| Cabinets | 24 sizes, recessed panel, Dover White | Sheets A6.0 to A6.2 and G1.1 |
| Plants | 19 species | Planting schedule, sheets L100, L101, L200 |
| Other models | Doors, windows, lights, gutters, condenser, site items: the earlier geometry saved as v2 files, not rebuilt | Architect's models and plans |

Sizes come from the submittals. Small details (knobs, buttons, handle shapes) were modeled by eye from the submittal pictures. Plant leaves are drawn somewhat larger than life so the plants look full.

## Textures (`Textures_v2`)
- From polyhaven.com, license CC0 (free for any use), 1K size: white_stucco, concrete_floor_02, brushed_concrete, clean_asphalt, asphalt_02, gravel_floor_02, laminate_floor_02, oriented_strand_board, forrest_ground_03.
- Drawn by `Pipeline/make_textures.py`: shingles, granite, wall tile, carpet, drywall, lumber, brushed metal, lawn, pine straw. They imitate the specified products; they are not product photos.
