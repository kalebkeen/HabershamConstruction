# Habersham Row Phase 2 construction simulator

A 4D model of the job: move through the schedule, fly over the site and walk through the apartments. Built with Unreal Engine 5.7 for Windows.

## Run it
Download **HabershamSimulator.exe** from [Releases](https://github.com/kalebkeen/HabershamConstruction/releases/latest) and double-click it. The first start unpacks a `Habersham Simulator` folder next to it. Unreal is not needed.

Needs 64-bit Windows 10 or 11, a DirectX 12 graphics card and about 3 GB of free space. The file is not code-signed, so Windows may warn about an unknown publisher.

The plan sheets are inside the exe: look at something, press I, then Tab to hold up the drawings that show it. Right-click a sheet to type a note on it; N lists all your notes and opens the sheet of the one you click. They are kept in `Documents\Habersham Simulator\plan_notes.json`. They are not in this repository, and neither are the newer product models; a copy built from the source runs without them.

**Zombie mode** is off at every start. Tick "Zombie mode (bodycam view)" in the panel while on foot. Enter, or "Start the game", begins the rounds: 10 zombies in the first, coming one after another from all sides, up to 100 from round 30, with at most 24 on their feet at a time and 30 seconds between rounds to find guns. Early rounds walk, later ones run and take more hits. It is always night in this mode: you see 50 ft around you, 100 ft with the flashlight (F). Guns come with all the ammo you can carry, and one zombie in ten (fewer in late rounds) drops ammo or health, picked up by walking over it. What kills a zombie decides how it goes down (head snapped back, thrown by a shotgun, spun by the sniper rifle, to its knees from a blade and so on), and real physics finishes the fall; a leg shot leaves it crawling, and heads and limbs can come off. Each gun reloads its own way, and with the shotgun or the sniper rifle you can stop loading early by firing. You can break the buildings: the axe (4), and the shotgun from close by, knock holes in walls, doors and windows, and an explosive charge (G) blows a way through a wall or a floor. You have 3 charges and get 2 more after each round. Zombies come through the holes too, and climb in through windows they can reach once they have beaten the glass out. Hold F at a door, a window or a hole to nail planks over it, up to six; hold E to pull them off again. You start with 6 planks and can carry 20; stacks lie about the buildings and walls you chop give some. Zombies go round if there is another way near by, and otherwise tear the planks off, faster the more of them there are and the later the round. You can shoot and stab between the planks, and they can reach you if you stand against them. Slabs, stairs and roofs stay, and everything stands again when the mode is turned off or a new game starts. The zombies, bodycam arms and weapons are in the exe but not in this repository.

## Work on it
- `Source`, `Config`, `Content`: the Unreal project. Set the Unreal folder in `Scripts/env.bat`, then run `Scripts/build.bat` and `Scripts/run.bat`.
- `JobData`: the model and schedule the program reads.
- `Pipeline`: the Python and Blender scripts that make `JobData` and the models. They also need the plans, 3D models and schedule files, which are not in this repository.
- `Models_v2`, `Textures_v2`: Blender models and textures. See `ASSET_SOURCES.md`.
- `Scripts/package.bat`: makes the stand-alone program. `Scripts/test.bat`: runs the tests.
