# Tools for mod makers

Small Python scripts for making Dirt Town mods. Python 3.8 or newer, nothing else to install. (The game's own
packer, `mod_build.py` in the game's mod kit, needs Python 3.11.) None of them change
the game: they only read `data.pack` and write the files you ask for.

Copy them into your Dirt Town folder (or anywhere, and pass `--game` to `dt_files.py`). Run them from a command
window: in the folder, type `cmd` in Explorer's address bar and press Enter.

| script | for |
|---|---|
| `dt_files.py` | the game's own files: list them, copy any out to start from |
| `dt_mesh.py` | models: look inside a `.mesh`, turn a Blender OBJ into a `.mesh`, and a `.mesh` back into an OBJ |
| `dt_walk.py` | walk files: make one for a model, fix its hash after a model change, check a folder |
| `dt_check.py` | a mod in the game's own format (format 2): finds what the game would refuse, before you start it (Python 3.11) |
| `dt_glb.py` | a `.mesh` to a GLB for the game's own mod packer (see [docs/OFFICIAL_MODS.md](../docs/OFFICIAL_MODS.md#dt_glbpy)) |
| `vsenv.bat` | (for building the loader) finds Visual Studio |

## dt_files.py

```
python dt_files.py list                         every file in the game's data
python dt_files.py list machines/               only paths with this text
python dt_files.py get machines/hooklift.toml   one file, to .\game_files\machines\hooklift.toml
python dt_files.py get "machines/*.toml"        every file that matches
python dt_files.py get ui/machines --out mydir  a folder, into mydir
```

See [docs/GAME_FILES.md](../docs/GAME_FILES.md).

## dt_mesh.py

```
python dt_mesh.py info model.mesh                            parts, pivots, sizes, materials, colours
python dt_mesh.py toobj model.mesh model.obj                 to OBJ + MTL, for Blender
python dt_mesh.py obj my.obj my.mesh --like stock.mesh       OBJ to .mesh, part names and pivots from a stock model
```

Options for `obj`: `--like`, `--pivot NAME=X,Y,Z`, `--scale S`, `--turn`, `--linear-colours`. See
[docs/MODELS.md](../docs/MODELS.md).

## dt_walk.py

```
python dt_walk.py make my.mesh --offset 0,-1.02,0.095 --box wheel_fl,wheel_fr   a new walk file
python dt_walk.py rehash my.mesh my.walk.toml                                    only update its mesh_hash
python dt_walk.py check machines                                                 every model in a folder
python dt_walk.py hash my.mesh                                                   print the hash
```

See [docs/MODELS.md, walk files](../docs/MODELS.md#6-walk-files).

## dt_check.py

The game reads its own mods only at start, and refuses a whole mod for one wrong key. `dt_check.py` finds most of
those refusals without the game, in a second:

```
python dt_check.py mods\my_mod\official\my_mod_f2      one mod folder (the one with mod.toml)
python dt_check.py --all mods                          every mod folder under mods
```

It checks `mod.toml`, ids and names, the tables an item may have and how many, the joint order and which body hangs
from which, the 32 state slots (2 for each articulation and each bogie), signals that name no unit, the rows that need
each other (seat, engine, tracks or wheel drive, axles on exactly two lines, bogies, steers on motored articulation
axes, roll springs, container and tailgate, ram `load` and `revs`), file sizes, packed meshes and WAV files (mono
16-bit PCM). Errors are what the game would refuse; notes are things to look at. Exit code 1 when anything is refused.

It doesn't check number ranges or every key the game knows, so the Mods page in the game is still the last word.
