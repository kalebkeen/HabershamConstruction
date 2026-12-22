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
| Windows and patio doors | Andersen 200 Series double hung, 4 over 4 simulated divided lites with shadow bar, locks, lift handles, opening control devices, half screen; exterior and interior trim. Fiberglass French patio doors, 3/4 glass with divided lites, raised panel, satin nickel lever and deadbolt, ADA threshold. One model for each opening shape in the architect's model, fitted to it | Window and door schedules and details A5.4, A5.5; WOCD submittal (Phase 1) |
| Doors | Masonite Riverside 5-panel interior doors (lever on floor 1, knob on floors 2 and 3), steel 2-panel unit entry doors in each building's color with the Saffire LX-D reader deadbolt, viewer and hinges, door frames with 1x4/1x6 casing, entry frames with the breezeway trim. Made at each door's own size | Door schedule and notes A5.5, finish schedules G1.1 |
| Light fixtures | E5.1 types A, C, L, P, Q, T, WP, WP1, X and the type H fan (Kichler 330016WH) | Lighting fixture schedule E5.1 |
| Pantries, draftstops, project sign | Vinyl coated wire pantry shelves (A6.0/A6.1 detail 14); 1/2 in. gypsum draftstops and Cendrex PFI 24x48 access doors (A4.0, A5.2); Habersham Row sign (C820, Wood Concepts drawing) and Barn Light bullet lights, type S (E5.1) | Plans; sign detail C820. The bullet light has no cut sheet: shape by eye |
| Equipment | Goodman GLZS4 heat pump condenser; Salsbury 3300 cluster box units (four 3316 at Structure C; a 3306 and a 3316 at each Structure A) | Heat pump schedule M1.1; signed mailbox layout, Aug 13, 2026 |
| Other models | Gutters, downspouts, rails, site items and the rest: the earlier geometry saved as v2 files, not rebuilt | Architect's models and plans |

Sizes come from the submittals. Small details (knobs, buttons, handle shapes) were modeled by eye from the submittal pictures. The light fixtures, door hardware, condenser and mailboxes have no Phase 2 submittal: their shapes follow the products the schedules name, from general knowledge of those product lines, not from cut sheets. Plant leaves are drawn somewhat larger than life so the plants look full.

## Textures (`Textures_v2`)
- From polyhaven.com, license CC0 (free for any use), 1K size: white_stucco, concrete_floor_02, brushed_concrete, clean_asphalt, asphalt_02, gravel_floor_02, laminate_floor_02, oriented_strand_board, forrest_ground_03.
- Drawn by `Pipeline/make_textures.py`: shingles, granite, wall tile, carpet, drywall, lumber, brushed metal, lawn, pine straw. They imitate the specified products; they are not product photos.

## Effects
- Flames: Vefects Free Fire, a free Unreal asset pack, used as it is (`Content/Vefects/Free_Fire/Shared`). It is not in the GitHub repository; without it a fire shows as smoke and light only.

## Footsteps and fire hydrants (Fab asset packs)
- Footsteps: Essential Footsteps, a Fab asset pack, Fab Standard License (`Content/Essential_Foosteps_SK`; the boots walking sounds). It is not in the GitHub repository; without it walking is silent.
- Fire hydrant: Firehydrant, a Fab asset pack, Fab Standard License (`Content/Firehydrant/Props/SM_FireHydrant`), scaled to stand 31 in. above grade. It is not in the GitHub repository; without it the four hydrants use our own model (`Pipeline/blender/site_parts.py`).

## Songs
- Music for the workers' radios: songs the owner licensed (`Music_src`, made into `Content/WorkerRadio` by `Scripts/make_music.bat`). They are not in the GitHub repository; without them there is no music.

## Zombie models (`Content/Zombies`; zombie mode starts with `High/SuitCombo`, then the others in turn)
- Six models of our own (Suit, Gaunt, OldShirt, Woman, Worker, TeeShirt), built 2026-12-21 with scripts from the MakeHuman base mesh, clothes, hair and skin assets.
- License: the MakeHuman 1.1.1 package files carry AGPLv3 headers; the MakeHuman project's current LICENSE.md says its bundled assets are CC0 and that exports belong to the user.
- `High/SuitCombo` is our Suit with a new jacket shape made with TRELLIS.2 from a reference picture that uses a tweed photo by devin rowe (CC BY 3.0).
- `SKEL_Zombie` is a copy of Epic's mannequin skeleton from the Fab pack Infected NPC Sampler, so the folder is not in the GitHub repository.

## Zombie mode (Fab asset packs)
None of these are in the GitHub repository. Without them zombie mode leaves out what is missing; the rest of the simulator does not use them.
- Zombie Animation Pack: Standard, by QuokkaVoid (`Content/ZombieAnimationPack`): 32 animations, each for the UE4 and UE5 mannequins.
- Weapons FREE - Low Poly 3D Models Pack, by Ithappy (`Content/Weapons_Free`). The weapons of zombie mode; without it the mode has none. Their handling sounds and those of the rounds are our own, made by `Scripts/make_weapon_sounds.py` (`Content/Habersham4D/Sounds`). The shots are real recordings from the Free Firearm Sound Library by Ben Jaszczak, Brian Nelson, Kevin Heras and Matthew Nanney, CC0, https://opengameart.org/content/the-free-firearm-sound-library (Smith & Wesson 642, Mossberg, AK-47, Mosin Nagant), cut and made louder by `Scripts/make_gun_sounds.py`; the library itself is not in the repository. `Scripts/make_weapon_parts.bat` cuts the rifle's handle and the sniper rifle's bolt loose from its models for the reloads and makes the shells, rounds and speed loader (`Content/Weapons_Free/Habersham`, also not in the repository). The blood and torn parts are our own (`Scripts/make_gore.bat`).
- Infected NPC Sampler, by Cosindra (`Content/InfectedNPCSampler`): 11 animations for the UE5 mannequin.
- Zombie Survival Bodycam Kit V1.1, by 3D-FFAssets: the bodycam look (arms, flashlight, lens, camera shakes, sounds), copied without its levels to `Content/FirstPersonHorrorKit`. The untouched original project is kept beside this one in `ZombieBodycamKit`.
