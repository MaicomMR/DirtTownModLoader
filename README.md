# Dirt Town Mod Loader

One small file that loads Dirt Town mods. Maps, new machines and trailers in the store, the F10 spawner, and code
mods. No launcher, no installer, no mod manager needed and it doesnt change any of the games files. Delete one file
and the game is back to normal.

Version 2.0.5, made for Dirt Town 0.1.0 9b728dc85f75. That build is on both Steam branches, public and staging, so
it works on either one: no need to switch branch. [Game versions](docs/GAME_VERSIONS.md) has the details.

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
  the seat of a machine), At the station, another one of the same, Send back. What it brings is yours like a bought
  machine
- Modded machines in the store at their own price, and no machine limit (you can turn that off)
- Y in any hook truck locks and unlocks the tailgate of the dump body, the game has it but never gave it a key
- Settings for each mod in `mod_configs\<mod>.ini`, edit in Notepad and the game picks it up in a second
- Maps from mods show up in your sites list and leave it again when you delete the mod
- Tells you when something is wrong (a game build it is not made for, broken zip, a mod made for another loader) and writes a log,
  `mods\modloader.log`
- If an old mod zip puts an older `version.dll` back, the newer loader puts itself back on the next start

## Install

1. Right click Dirt Town > Manage > Browse local files
2. Unzip the loader into that folder so `version.dll` is right next to `dirttown.exe`
3. Drop the zips of the mods you want into the `mods` folder
4. Start the game, a note at the top says Mod Loader 2.0.5 loaded. In a site press F10

Public or staging branch, both work.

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
Either. Public and staging are the same game build right now (0.1.0 9b728dc85f75), and the loader goes by the
build, not the branch. When the game updates and the loader doesnt know the new build yet, maps and file mods still
load and the loader tells you once that the machine stuff is off until a loader update. More in
[docs/GAME_VERSIONS.md](docs/GAME_VERSIONS.md).

**A mod doesnt show up**
Check `version.dll` is right next to `dirttown.exe`, the mod is directly in `mods` (not in another folder) and its
name doesnt start with `_`. Then open `mods\modloader.log`, it says what it found and why anything was skipped.

**Does it touch my saves?**
No. If you remove a mod its machines load as the game machine they were built on, and come back when the mod is back.

**Multiplayer?**
Made and tested in single player. If you play together everyone should have the same loader and mods.

**How do I update?**
A mod: replace its zip. The loader: unzip the new one over the old one. When the game updates the machine features
turn off with a message until theres a loader update.

**Found a bug?**
Open an [issue](https://github.com/veilednet/DirtTownModLoader/issues) with your `mods\modloader.log` and the mods
youre using (the log has the game build and branch). More in [docs/FAQ.md](docs/FAQ.md).

## For mod makers

The format is free to use for any mod. Most mods need no programming, just files and a short `mod.toml`.
**Start at [docs/README.md](docs/README.md)**, it says which page you need.

- [docs/QUICKSTART.md](docs/QUICKSTART.md) - your first mod in 15 minutes: a picture, then a truck in the store
- [docs/GAME_FILES.md](docs/GAME_FILES.md) - get the games own files out of `data.pack` and what each one does
- [docs/MAKING_MODS.md](docs/MAKING_MODS.md) - step by step: overrides, a machine in the store, trailers, maps,
  settings, packing
- [docs/MODELS.md](docs/MODELS.md) - 3D models: the `.mesh` format, parts, Blender to game, walk files
- [docs/MOD_FORMAT.md](docs/MOD_FORMAT.md) - every `mod.toml` field
- [docs/CODE_MODS.md](docs/CODE_MODS.md) - the SDK for code mods: events, the API, settings, drawing with the games
  Dear ImGui
- [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) - every log line that means something is wrong, and the fix
- [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) - getting a mod made for another loader to load here
- [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md) - what the loader does inside
- [tools/](tools) - `dt_files.py` (game files), `dt_mesh.py` (models, OBJ in and out), `dt_walk.py` (walk files)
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
