# Dirt Town Mod Loader

**One small file that loads Dirt Town mods: maps, data tweaks, new machines and trailers in the shop, and code mods.
No launcher, no installer, and nothing in the game's own files is changed on disk.**

Version 2.0.0 - for Dirt Town on Steam (app 5275590), made and tested on the `staging` branch (game build 0.1.0 9b728dc85f75).

[Download (GitHub releases)](https://github.com/veilednet/DirtTownModLoader/releases/latest) - [Nexus page](https://www.nexusmods.com/dirttown/mods/87) -
[FAQ](docs/FAQ.md) - [Making mods](docs/MAKING_MODS.md) - [Code mods](docs/CODE_MODS.md)

![Machines from mods built on the loader: the Long-hood dump truck, the Long-hood tractor with its lowboy, and the compact track loader](docs/images/lineup.jpg)

## What it is

The Dirt Town Mod Loader is a `version.dll` that you put next to `dirttown.exe`. Windows loads it with the game, and
it then loads every mod in the game's `mods` folder: it hands the game a mod's files in place of its own, installs
mod maps into your site list, adds mods' machines, attachments and trailers to the shop and to its F10 spawner, and
starts code mods. You install it once; after that, a mod is just a zip you drop into `mods`. Everything happens in
memory while the game runs. Delete `version.dll` and the game is exactly as it was.

## Features

**For players**

- Install once, then drop mod zips (or unzipped folders) into `Dirt Town\mods\`. Zips are unpacked for you, once, and
  the unpacked copy goes away when you delete the zip.
- Turn a mod off by putting `_` in front of its name (`_MyTruck.zip`), or with `enabled = false` in its `mod.toml`.
- Settings for each mod in plain text files, `Dirt Town\mod_configs\<mod>.ini`, written for you the first time a mod
  loads. Change a key in Notepad and save: the game picks it up within a second, no restart.
- Clear messages instead of silent failures: a message box (shown once) when a mod needs a newer loader, a zip is
  damaged, something was made for another mod loader, or the game is not the build the machine features are for.
- `mods\modloader.log`, written fresh at every start: what was found, what was loaded, and why something was not.
- A line on the main menu ("Mod Loader active - v2.0.0 - N mods installed") and a note at the top of the screen
  when the game starts, so you can see it is running.
- If an older mod zip puts an older `version.dll` back next to the game, the newer loader restores itself on the
  next start.

**The F10 spawner** (in a site)

- Every machine, attachment and trailer the game can order, the mods' ones first (with the mod's name on a tag),
  the game's own folded away under a bar.
- **Bring to me** - next to you, on foot or while you sit in a machine (it is put down beside the machine you drive).
- **At the station** - at the site's forward station. If yours is already out on the site, it is moved there, free.
- **Another one** - press Bring to me again while yours is beside you and you get another one, as many as you like,
  each yours and kept in the save.
- **Send back** and **Remove** - send yours back to the depot, or (mods' machines) give it up completely.
- What the spawner brings is yours, as if you bought it: the forward station's board lists it and the save keeps it.
- Optional **no machine limit** (on by default): a site takes any number of machines. The key and this option are in
  `mod_configs\mod_loader.ini`.

**Data mods**

- Replace or add any of the game's data files (machines, props, sounds, pictures, text) by putting a file at the
  same path in your mod.
- Custom sites (maps): copied into every player profile's site list, and taken out again when the mod is removed.
- New machines, attachments and trailers as `[[catalog]]` rows in `mod.toml`: in the shop at their own price, in
  the spawner, on the forward station's board, in the editor's spawn list, in saves, and spawnable on every map.
- Machine variants (`class` + `kind`): a new machine built on a game class, with its own spec, so it never replaces
  the stock one.
- Trailers with their own specs (a lowboy, an end dump, a tanker built on the game's trailer classes).
- Loose boxes for hook trucks, each with its own file.
- Data-driven row flags: `voice` (another engine sound, with turbo / gain / spool tuning), `dump_only` and
  `lift_axle_up` for hook trucks, `water_tank` for trailers (fill from water, spray it out).
- Moving parts by part name in a model: steering wheel and gauge needles, telescopic hoist stages, drawn tandem
  wheels.
- Text edits of game files (`[[site_edit]]`: find and replace, or append), applied in memory.

**Code mods**

- A `.dll` in a mod's folder is loaded at start.
- An event hub, so mods never patch the game themselves: `tick`, `frame`, `draw_item`, `trailer_item`,
  `trailer_mask`, `physics_step`, `machine_panel`, `cab_screen`, `camera`. A hook is only put into the game when some
  mod's `mod.toml` asks for it.
- A small C API (`sdk/modloader.h`): settings and hotkeys from `mod_configs`, cards and notes on screen in the game's
  paper style, the mouse for your own window, the game's own Dear ImGui and fonts, the machine you drive, where you
  are, a machine's name.
- `sdk/paper.h`: draw your own windows in the same paper look as the spawner.

**Compatibility**

- Mods made for the Dirt Town Spawn Menu kit (for example the long-nose hook truck and the water tank) work
  without the kit's installer.
- `mod.toml` keys made for other loaders are ignored instead of breaking the mod.
- Every place in the game's code the loader changes is checked first; if the game is not what the loader expects,
  that part stays off and the log says why. See [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## Install in 1 minute

1. **For machines from mods, switch the game to staging:** in Steam, right-click Dirt Town > Properties > Betas,
   choose `staging` and let Steam update. (Maps and other file mods also work on the public branch.)
2. Open the game folder: right-click Dirt Town > Manage > Browse local files (the folder with `dirttown.exe`).
3. Unzip `DirtTownModLoader_2.0.0.zip` into that folder, so that `version.dll` sits right next to `dirttown.exe`.
4. Drop the zips of the mods you want into the `mods` folder there, as they are.
5. Start the game. A note at the top says "Mod Loader 2.0.0 loaded". In a site, press **F10** for the spawner.

```
Dirt Town\
  dirttown.exe
  version.dll                 <- the loader
  mods\
    mod_loader\               <- the loader's readme and a spare copy (from its zip)
    HeavyHaul_2.0.zip         <- mods, as zips or folders
    cedar_creek\
    modloader.log             <- written at every start
  mod_configs\
    mod_loader.ini            <- spawner key, machine limit
    heavy_haul.ini            <- one file per mod that has settings
```

## Uninstall

Delete `version.dll` next to `dirttown.exe`. The game then runs without any mods: it does not look at the `mods`
folder by itself. You can also delete `mods` and `mod_configs` if you want them gone.

Maps that the loader copied into your site list stay there until you remove them: to take one out, delete its mod
first and start the game once with the loader still installed, or delete the site's folder from
`%APPDATA%\Dirt Town\<player id>\sites\`. Your saves are never touched.

## Works with

The loader is its own download. These mods are built on it; each is one zip of `mods/<folder>/`, carries no
`version.dll`, and installs the same way.

| Mod | What it adds | Get it |
|---|---|---|
| Long-hood dump truck | A tri-axle dump truck with a front telescopic hoist and its own dump body | [Nexus 88](https://www.nexusmods.com/dirttown/mods/88) |
| Heavy Haul | Long-hood tractor, lowboy, flatbed pipe trailer, end dump and water tanker; load straps | [Nexus 79](https://www.nexusmods.com/dirttown/mods/79) |
| Diesel Smoke | Exhaust smoke from every diesel machine, with a tuning sheet (F11) | [Nexus 76](https://www.nexusmods.com/dirttown/mods/76) |
| Cab Screen | The cab's grade screen floating on your screen in chase view | [Nexus 82](https://www.nexusmods.com/dirttown/mods/82) |
| Cedar Creek | An owner-operator groundwork map with its own town | [Nexus 80](https://www.nexusmods.com/dirttown/mods/80) |
| Compact Track Loader | A 5 t track loader with its own grading bucket, rock bucket, breaker and grapple | `TrackLoader_2.0.zip` (Nexus page to come) |
| Dirt Town Trainer | An in-game menu: money, teleports, weather, blasting and more (works on both branches) | [Nexus 66](https://www.nexusmods.com/dirttown/mods/66) - [GitHub](https://github.com/veilednet/DirtTownTrainer) |

**Other mods work too.** Any mod laid out the way this loader reads (a folder or zip with a `mod.toml` and game
files, or an `override\` folder, see [docs/MAKING_MODS.md](docs/MAKING_MODS.md)) loads as it is, and so do mods
made for the Spawn Menu kit. Mods made for other mod loaders may not: see
[docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## FAQ

**Is it safe?**
It changes nothing on disk: `dirttown.exe` and `data.pack` stay exactly as Steam installed them. Its changes are
made in memory while the game runs, and every place it changes is checked first. The full source is in this
repository. Some antivirus programs are wary of any `version.dll` next to a game, because that is how this kind of
loader gets in; you can read and build the source yourself.

**Which game branch do I need?**
`staging` for machines, trailers, the spawner and code mods (they are made for game build 0.1.0 9b728dc85f75). On
the public branch, maps and file mods still load; the machine features stay off and the loader tells you once.

**Where are the settings?**
In `Dirt Town\mod_configs\`, next to the `mods` folder: `mod_loader.ini` for the loader (spawner key, machine
limit) and one `.ini` per mod that has settings. Open it in Notepad, change what is after `=`, save.

**I installed a mod but it doesn't show up.**
Check that `version.dll` is right next to `dirttown.exe`, the mod's zip or folder is directly in `mods` (not in a
sub-folder), and its name does not start with `_` or `.`. Then open `mods\modloader.log`: it lists every mod folder
it found and says why anything was skipped. Machines need the staging branch.

**I have another mod loader. Can I use both?**
No. Every Dirt Town mod loader is a `version.dll` next to the game, and only one file can have that name. Pick one.
See [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) for which mods load here.

**Does it touch my saves?**
No. Saves keep mods' machines by name; if you remove a mod, its machines load as the game class they were built on,
and come back as the mod's machine when the mod is back.

**Does it work in multiplayer?**
It was made and tested in single player. If you play together, everyone should run the same loader and the same
mods.

**How do I update?**
A mod: replace its zip. The loader: unzip the new one over the old one. When Steam updates the game, file mods
usually keep working; the machine features turn themselves off (with a message) until a loader update for the new
build is out.

**How do I report a bug?**
Open an [issue](https://github.com/veilednet/DirtTownModLoader/issues) and attach `Dirt Town\mods\modloader.log`
from a start where the problem happened. Say which branch you are on and which mods you have.

More questions and answers: [docs/FAQ.md](docs/FAQ.md).

## For mod makers

- [docs/MAKING_MODS.md](docs/MAKING_MODS.md) - a step-by-step guide to data mods: overrides, a machine in the shop,
  trailers, sites, settings, packing.
- [docs/MOD_FORMAT.md](docs/MOD_FORMAT.md) - every `mod.toml` field, one by one.
- [docs/CODE_MODS.md](docs/CODE_MODS.md) - the SDK for code mods: events, the API, settings, drawing with the game's
  Dear ImGui.
- [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) - making a mod made for another loader load here.
- [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md) - what the loader does inside, step by step.
- [examples/](examples) - a tiny data mod and a tiny code mod.

The format is free to use for any mod.

## Building

You need Visual Studio 2022 or newer with the "Desktop development with C++" workload (Community is fine).

```
build.bat        -> build\version.dll
```

`build.bat` finds Visual Studio by itself (`tools\vsenv.bat`), or run it from an "x64 Native Tools Command Prompt".
Everything it needs is in this repository except one file:

**`src/kit_dec2.h` is not in this repository.** The loader's machine and catalog engine changes are ported
from the Dirt Town Spawn Menu kit, and `kit_dec2.h` holds the code and address tables taken from that kit
(generated from the kit's own files with porting tools that are not published here either). It is not ours to
publish, so the loader does not compile from this repository alone. Get the Spawn Menu kit from its own
release (Nexus Mods, Dirt Town mod 62); if you want to build the loader yourself, open an issue. The released
`version.dll` is on the [releases page](https://github.com/veilednet/DirtTownModLoader/releases/latest).

Code mods do not need any of this: they only need the headers in [`sdk/`](sdk) (see
[docs/CODE_MODS.md](docs/CODE_MODS.md)).

## Credits

- The machine variants, catalog rows, loose boxes and order path are ported from the Dirt Town Spawn Menu kit by
  Strxggle (a separate project; this loader is not affiliated with it).
- **Dear ImGui** by Omar Cornut and contributors (MIT license), in `third_party/imgui-1.92.9-docking`: the spawner
  and the code mods' windows draw with the same version the game uses.

## License

MIT, see [LICENSE](LICENSE). Copyright (c) 2026 veilednet. Dear ImGui keeps its own MIT license
(`third_party/imgui-1.92.9-docking/LICENSE.txt`).
