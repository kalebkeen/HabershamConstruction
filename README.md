# Habersham Row Phase 2 construction simulator

A 4D model of the job: move through the schedule, fly over the site and walk through the apartments. Built with Unreal Engine 5.7 for Windows.

## Run it
Download **HabershamSimulator.exe** from [Releases](https://github.com/kalebkeen/HabershamConstruction/releases/latest) and double-click it. The first start unpacks a `Habersham Simulator` folder next to it. Unreal is not needed.

Needs 64-bit Windows 10 or 11, a DirectX 12 graphics card and about 3 GB of free space. The file is not code-signed, so Windows may warn about an unknown publisher.

The construction drawings are not included. To see plan sheets on the clipboard (Tab), put a `PlanSheets` folder beside HabershamSimulator.exe.

**Zombie mode** is off at every start. Tick "Zombie mode (bodycam view)" in the panel while on foot. Enter, or "Start the game", begins the rounds: 10 zombies, then 5 more each time, with 15 seconds between them to find guns. It is always night in this mode. Guns come with all the ammo you can carry, and one zombie in ten drops ammo or health, picked up by walking over it. The zombies, bodycam arms and weapons are in the exe but not in this repository.

## Work on it
- `Source`, `Config`, `Content`: the Unreal project. Set the Unreal folder in `Scripts/env.bat`, then run `Scripts/build.bat` and `Scripts/run.bat`.
- `JobData`: the model and schedule the program reads.
- `Pipeline`: the Python and Blender scripts that make `JobData` and the models. They also need the plans, 3D models and schedule files, which are not in this repository.
- `Models_v2`, `Textures_v2`: Blender models and textures. See `ASSET_SOURCES.md`.
- `Scripts/package.bat`: makes the stand-alone program. `Scripts/test.bat`: runs the tests.
