# Dirt Town Mod Loader

One small file that loads Dirt Town mods. Maps, new machines and trailers in the store, the F10 spawner, and code
mods. No launcher, no installer, no mod manager needed and it doesnt change any of the games files. Delete one file
and the game is back to normal.

Version 2.2.0, for Dirt Town 0.2.0 6567e33bb70c, the staging build with the games own mods. My mods are staging
only for now: in Steam right click Dirt Town > Properties > Game Versions & Betas and pick staging. It still knows the
older d688fe6ae923 and 9b728dc85f75 too. [Game versions](docs/GAME_VERSIONS.md) has the details.

[Download](https://github.com/veilednet/DirtTownModLoader/releases/latest) - [Nexus page](https://www.nexusmods.com/dirttown/mods/87) -
[FAQ](docs/FAQ.md) - [Making mods](docs/MAKING_MODS.md) - [Code mods](docs/CODE_MODS.md)

![Machines from mods built on the loader](docs/images/lineup.jpg)

## IMPORTANT if you had any of my mods before

My mods all used to have their own `version.dll` in the zip. Now they all run on this loader and none of them have
it, old versions wont work right so uninstall and reinstall everything from scratch:

1. Delete `version.dll` next to `dirttown.exe`
2. In the `mods` folder delete my old folders: `heavy_haul`, `diesel_smoke`, `cab_screen`, `cedar_creek`, `trainer`,
   `dump_truck`, `mod_loader` (and `shop_unlock_models` if you have it)
3. Install this loader (below)
4. Redownload each of my mods and drag the `mods` folder from the zip into the game folder

## What it does

- Loads mods from the `mods` folder, zips as they are or unzipped folders. Put `_` in front of a name to turn one off
- F10 spawner in a site with every machine, attachment and trailer, modded ones first. Bring to me (on foot or from
  the seat of a machine), At the station, another one of the same, Send back, Remove. On staging it lists the forward
  stations own catalog, the games machines and the mods items, and orders are free. Remove gets rid of one you
  spawned (machines the site started with stay, the game always keeps those, but theyre not yours anymore)
- Puts vehicle mods made in the games own format into the games mods folder for you and keeps them up to date (on
  staging they are bought at the forward station)
- On 9b728dc85f75: modded machines in the store at their own price, and no machine limit (you can turn that off)
- Y in any hook truck locks and unlocks the tailgate of the dump body, the game has it but never gave it a key
- Settings for each mod in `mod_configs\<mod>.ini`, edit in Notepad and the game picks it up in a second
- Maps from mods show up in your sites list and leave it again when you delete the mod
- Tells you when something is wrong (a game build it is not made for, broken zip, a mod made for another loader) and writes a log,
  `mods\modloader.log`
- If an old mod zip puts an older `version.dll` back, the newer loader puts itself back on the next start
- If the game crashes the log ends with a `CRASH` line that says which file it happened in, a mods dll, the loader
  or the game

## Install

1. Right click Dirt Town > Manage > Browse local files
2. Unzip the loader into that folder so `version.dll` is right next to `dirttown.exe`
3. Drop the zips of the mods you want into the `mods` folder
4. Start the game, a note at the top says Mod Loader 2.2.0 loaded. In a site press F10

Staging branch for now.

```
Dirt Town\
  dirttown.exe
  version.dll                 <- the loader
  mods\
    mod_loader\               <- the loaders readme and a spare copy
    HeavyHaul_2.0.zip         <- mods, as zips or folders
    modloader.log             <- written every start
  mod_configs\
    mod_loader.ini            <- spawner key, tailgate key, machine limit
    heavy_haul.ini            <- one file per mod that has settings
```

## Uninstall

Delete `version.dll` next to `dirttown.exe` and the game runs without mods. You can delete `mods` and `mod_configs`
too. Maps the loader put in your sites list stay until you delete the mod and start the game once with the loader
still in, or delete the sites folder from `%APPDATA%\Dirt Town\<player id>\sites\`. Your saves are never touched.

## My mods (all need this loader)

| Mod | What it is | Get it |
|---|---|---|
| Long hood Dump Truck | Tri axle dump truck with a telescopic hoist and its own dump body | [Nexus 88](https://www.nexusmods.com/dirttown/mods/88) |
| Heavy Haul | Long hood tractor, lowboy, flatbed pipe trailer, end dump and water tanker, with load straps | [Nexus 79](https://www.nexusmods.com/dirttown/mods/79) |
| Diesel Smoke | Exhaust smoke from every diesel machine, tune it on F11 | [Nexus 76](https://www.nexusmods.com/dirttown/mods/76) |
| Cab Screen | The cab grade screen on your screen in chase view | [Nexus 82](https://www.nexusmods.com/dirttown/mods/82) |
| Cedar Creek Map | A 1 km farm town map where you run your own excavating company | [Nexus 80](https://www.nexusmods.com/dirttown/mods/80) |
| Dirt Town Trainer | In game cheat menu, works on both branches | [Nexus 66](https://www.nexusmods.com/dirttown/mods/66) - [GitHub](https://github.com/veilednet/DirtTownTrainer) |

Other mods made with a `mod.toml` or an `override` folder load too, and so do mods made for the Spawn Menu kit.
Mods made for other loaders might not, see [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md). Only one mod loader
can run at a time because they are all a `version.dll` next to the game.

## FAQ

**Is it safe?**
It doesnt change anything on disk, `dirttown.exe` and `data.pack` stay how Steam installed them. Everything happens
in memory while the game runs and every spot it changes is checked first. The full source is here. Some antivirus
programs flag any `version.dll` next to a game just because of what it is.

**Which branch do I need?**
Staging for my mods right now (0.2.0 6567e33bb70c, Steam build 27236198). Public is still 0.1.0 9b728dc85f75 and
the loader knows that one too (and the older staging build d688fe6ae923), it goes by the build, not the branch. When the game updates and the loader doesnt know the new build yet, maps and file mods still
load and the loader tells you once that the machine stuff is off until a loader update. Machines in the games own
mod format (the staging ones) are loaded by the game itself, so they keep working too. More in
[docs/GAME_VERSIONS.md](docs/GAME_VERSIONS.md).

**A mod doesnt show up**
Check `version.dll` is right next to `dirttown.exe`, the mod is directly in `mods` (not in another folder) and its
name doesnt start with `_`. Then open `mods\modloader.log`, it says what it found and why anything was skipped.

**Does it touch my saves?**
No. If you remove a mod its machines load as the game machine they were built on, and come back when the mod is back.

**Multiplayer?**
Not tested yet, its made and tested in single player. On staging the machines are the games own mods: the game checks
everyone has the same ones, file for file (the MODS page shows each mods content code), and refuses a join when they
differ. Nothing is downloaded for you, every player copies the same mods. Everything else the loader does (maps,
file mods, code mods, the F10 spawner) is only on your own PC, so everyone should have the same loader and mods.

**How do I get rid of a machine I spawned?**
F10, find its row, Remove. Send back only puts it back in the depot and it stays yours.

**The game wont start**
Copy `mods\modloader.log` before you start the game again (every start makes a new one) and send it. If it crashed
the last line starts with `CRASH` and says which file it was. Then put `_` in front of your mods one at a time to
find the one, or rename `version.dll` to `_version.dll` to check the loader.

**How do I update?**
A mod: replace its zip. The loader: unzip the new one over the old one. When the game updates the loaders own
machine features (spawner, catalog machines, code mod events) turn off with a message until theres a loader update.
Machines in the games own format keep working.

**Found a bug?**
Open an [issue](https://github.com/veilednet/DirtTownModLoader/issues) with your `mods\modloader.log` and the mods
youre using (the log has the game build and branch). More in [docs/FAQ.md](docs/FAQ.md).

## For mod makers

The format is free to use for any mod. Most mods need no programming, just files and a short `mod.toml`.
**Start at [docs/README.md](docs/README.md)**, it says which page you need.

- [docs/QUICKSTART.md](docs/QUICKSTART.md) - your first mod in 15 minutes: a picture, then a truck in the store (public)
- [docs/GAME_FILES.md](docs/GAME_FILES.md) - get the games own files out of `data.pack` and what each one does
- [docs/MAKING_MODS.md](docs/MAKING_MODS.md) - step by step: overrides, a machine in the store, trailers, maps,
  settings, packing
- [docs/MODELS.md](docs/MODELS.md) - 3D models: the `.mesh` format, parts, Blender to game, walk files
- [docs/MOD_FORMAT.md](docs/MOD_FORMAT.md) - every `mod.toml` field
- [docs/CODE_MODS.md](docs/CODE_MODS.md) - the SDK for code mods: events, the API, settings, drawing with the games
  Dear ImGui
- [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) - every log line that means something is wrong, and the fix
- [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) - getting a mod made for another loader to load here
- [docs/OFFICIAL_MODS.md](docs/OFFICIAL_MODS.md) - machines on staging: the games own mod format, its limits, and
  moving a loader machine mod to it
- [docs/GAME_VERSIONS.md](docs/GAME_VERSIONS.md) - which game builds mods work on
- [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md) - what the loader does inside
- [tools/](tools) - `dt_files.py` (game files), `dt_mesh.py` (models, OBJ in and out), `dt_walk.py` (walk files),
  `dt_glb.py` (a .mesh to a GLB for the games own packer)
- [examples/](examples) - a small data mod and a small code mod

## Building

You need Visual Studio 2022 or newer with the "Desktop development with C++" workload.

```
build.bat        -> build\version.dll
```

`build.bat` finds Visual Studio by itself (`tools\vsenv.bat`).

**`src/kit_dec2.h` is not in this repo.** The machine and store part is ported from the Dirt Town Spawn Menu kit and
`kit_dec2.h` holds the code and address tables taken from that kit. Its not ours to publish, so the loader doesnt
build from this repo alone. If you want to build it yourself open an issue. The released `version.dll` is on the
[releases page](https://github.com/veilednet/DirtTownModLoader/releases/latest). Code mods dont need any of this,
just the headers in [`sdk/`](sdk).

## Credits

- The machine variants, store rows, loose boxes and order path are ported from the Dirt Town Spawn Menu kit by
  Strxggle (separate project, not affiliated)
- **Dear ImGui** by Omar Cornut and contributors (MIT), in `third_party/imgui-1.92.9-docking`

## License

MIT, see [LICENSE](LICENSE). Copyright (c) 2026 veilednet. Dear ImGui keeps its own MIT license
(`third_party/imgui-1.92.9-docking/LICENSE.txt`).
