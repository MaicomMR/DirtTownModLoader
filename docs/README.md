# Making mods for Dirt Town: start here

Everything you need to make a mod that runs on the Dirt Town Mod Loader. No programming is needed for most mods:
a mod is a folder of files plus a short `mod.toml`. Code is only for new behaviour (keys, windows, moving parts).

## Which page do I need?

| I want to... | Read |
|---|---|
| make my first mod, step by step, in a few minutes | [QUICKSTART.md](QUICKSTART.md) |
| see the game's own files to copy and change | [GAME_FILES.md](GAME_FILES.md) |
| replace a picture, sound or setting of the game | [MAKING_MODS.md, step 4](MAKING_MODS.md#4-replacing-and-adding-game-files) |
| add a machine, attachment or trailer to the store and the F10 spawner (public 9b728dc85f75; on staging see OFFICIAL_MODS.md below) | [MAKING_MODS.md, steps 5 to 7](MAKING_MODS.md#5-adding-a-machine-to-the-store) |
| make or change a 3D model (`.mesh`) | [MODELS.md](MODELS.md) |
| add a map | [MAKING_MODS.md, step 8](MAKING_MODS.md#8-sites-maps) |
| add props (posts, signs, fences, walls, buildings) to a map | [MAKING_MODS.md, props](MAKING_MODS.md#props-posts-signs-walls-and-buildings) |
| change a few lines of a big game file | [MAKING_MODS.md, step 9](MAKING_MODS.md#9-editing-a-game-file-instead-of-replacing-it) |
| look up a `mod.toml` key | [MOD_FORMAT.md](MOD_FORMAT.md) |
| write code: keys, windows, cards, my own logic | [CODE_MODS.md](CODE_MODS.md) |
| use the loader from a Luau script, or add Luau functions from a code mod | [LUAU.md](LUAU.md) |
| turn on the tools for mod makers (inspector, hot reload) | [MODDER_MODE.md](MODDER_MODE.md) |
| find where the game keeps a value (the inspector, modder mode) | [INSPECTOR.md](INSPECTOR.md) |
| rebuild a code mod while the game runs | [HOT_RELOAD.md](HOT_RELOAD.md) |
| check a mod in the game's format before starting the game | [tools/README.md, dt_check.py](../tools/README.md#dt_checkpy) |
| see what is coming next for modders | [ROADMAP.md](ROADMAP.md) |
| find out why my mod does not show up or work | [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| port a mod made for another loader | [COMPATIBILITY.md](COMPATIBILITY.md) |
| know which game builds and Steam branches mods work on, or say which ones my mod is for | [GAME_VERSIONS.md](GAME_VERSIONS.md) |
| make machines in the game's own mod format (staging, game d688fe6ae923 and later), or move a loader machine mod to it | [OFFICIAL_MODS.md](OFFICIAL_MODS.md) |
| know what the loader does inside the game | [HOW_IT_WORKS.md](HOW_IT_WORKS.md) |
| answers for players | [FAQ.md](FAQ.md) |

## The tools

Four small Python scripts in [`tools/`](../tools) (Python 3.8 or newer, nothing else to install):

| script | what it does |
|---|---|
| [`dt_files.py`](../tools/dt_files.py) | lists the game's data files and copies any of them out, so you can start from the game's own |
| [`dt_mesh.py`](../tools/dt_mesh.py) | shows what is in a `.mesh`, turns a Blender OBJ into a `.mesh`, and a `.mesh` back into an OBJ |
| [`dt_walk.py`](../tools/dt_walk.py) | makes a model's walk file (what you stand on) and keeps its hash right when the model changes |
| [`dt_glb.py`](../tools/dt_glb.py) | turns a `.mesh` into a GLB for the game's own mod packer ([OFFICIAL_MODS.md](OFFICIAL_MODS.md#dt_glbpy)) |

The game's own packer, `tools/mod_build.py` in the game's mod kit, needs Python 3.11 or newer.

More in [tools/README.md](../tools/README.md).

## Examples to copy

- [`examples/data_mod`](../examples/data_mod): the smallest mod there is, one picture replaced
- [`examples/code_mod`](../examples/code_mod): the smallest code mod, a key, a note and a card
- The released mods are full examples of everything below: their `mod.toml` files are commented. The Long-hood
  Dump Truck (a hook-truck variant with its own body, data only), Heavy Haul (a tractor variant and four trailers,
  with a code DLL), Cedar Creek (a map with its own props).

## Words used in these docs

| word | what it means |
|---|---|
| **data** | the game's own files (machines, pictures, sounds, maps), packed in `data.pack`. Every file has a path like `machines/hooklift.toml` |
| **override** | your file at the same path as a game file: the game gets yours instead |
| **class** | one of the game's machine types, with its own physics, controls and code: `hooklift`, `tractor`, `excavator`, `bale_trailer`... A mod cannot add a class, it builds on one |
| **variant** (or **kind**) | a machine of a class with its own file, model and numbers: `hooklift_d379` is the `hooklift` class, kind `d379` |
| **spec** | what the game reads from a machine's file: its mass, engine, wheels, model. A variant has its own spec, so the stock machine stays as it is |
| **row** (catalog row) | a `[[catalog]]` block in `mod.toml`: one machine, attachment or trailer for the store and the spawner |
| **row name** | the `name` of a row, also the name of the machines made from it (`lowboy`, `lowboy_2`). It is not a class: when anything asks the game to spawn a mod machine, the kind it asks for is the class (`bale_trailer`) and the row name is the machine's name. The loader's spawner does this for you |
| **mod id** | your mod's folder name (`my_truck`). It names the settings file `mod_configs\my_truck.ini` and is the name your code uses |
| **build** (game build) | one exact `dirttown.exe`, named by the 12 hex digits after the game's version: `0.1.0 9b728dc85f75`. Machines, the spawner and code mods' events need one of the builds the loader knows; file-only mods and maps work on any build. See [GAME_VERSIONS.md](GAME_VERSIONS.md) |
| **branch** | Steam's `public` or `staging` (the beta). A branch only points to a build: on 2026-12-08 public is 0.1.0 9b728dc85f75 and staging 0.2.0 6567e33bb70c |
| **walk file** | `<model>.walk.toml`: boxes the player stands on and that dirt rests on, made for one exact `.mesh` |

## The rules that keep every mod working together

1. Never change `dirttown.exe` or `data.pack` on disk. The loader does everything in memory.
2. Never ship `version.dll` or a `mod_configs\*.ini` in your zip. The loader is its own download, and the
   settings files belong to the player.
3. Use names of your own for new files (`machines/hooklift_mytruck.toml`, not `machines/truck2.toml`).
4. Put machines in `[[catalog]]` rows on 9b728dc85f75, or in the game's own format in `official\` for
   d688fe6ae923 and later, never into a map's file.
5. Code mods ask the loader for events. They never patch the game's code themselves.
6. Ship only the files you made or changed, never a copy of the game's data.
7. Write `loader = "2.0"` (or newer) in `mod.toml`, so players with an older loader get a clear message.

Questions, or something these pages do not answer: open an
[issue](https://github.com/veilednet/DirtTownModLoader/issues). If you need an event the loader does not have yet,
ask there too.
