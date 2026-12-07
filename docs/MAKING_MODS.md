# Making data mods

A step-by-step guide to mods made of files: replacing game files, adding a machine to the store, trailers, maps and
settings, then packing and testing. No programming needed. New here? [QUICKSTART.md](QUICKSTART.md) gets you to a
working mod in 15 minutes, and [README.md](README.md) lists every page. For code (DLL) mods see
[CODE_MODS.md](CODE_MODS.md); every `mod.toml` field is listed in [MOD_FORMAT.md](MOD_FORMAT.md); models are in
[MODELS.md](MODELS.md); when something does not work, [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

## Contents

1. [What you need](#1-what-you-need)
2. [The folder](#2-the-folder)
3. [mod.toml](#3-modtoml)
4. [Replacing and adding game files](#4-replacing-and-adding-game-files)
5. [Adding a machine to the store](#5-adding-a-machine-to-the-store)
6. [Attachments and loose boxes](#6-attachments-and-loose-boxes)
7. [Trailers](#7-trailers)
8. [Sites (maps)](#8-sites-maps)
9. [Editing a game file instead of replacing it](#9-editing-a-game-file-instead-of-replacing-it)
10. [Settings for players](#10-settings-for-players)
11. [Packing it as a zip](#11-packing-it-as-a-zip)
12. [Testing](#12-testing)
13. [Common mistakes](#13-common-mistakes)

## 1. What you need

- Dirt Town on the game build the loader is made for if your mod adds machines (0.1.0 9b728dc85f75: public and
  staging both have it). Mods that only replace files or add a map work on any build. See [GAME_VERSIONS.md](GAME_VERSIONS.md).
- The loader installed: `version.dll` next to `dirttown.exe`.
- A text editor for `.toml` files, and whatever you use to make meshes and pictures.
- The game's own files as a reference. They are packed in `data.pack`: copy any of them out with
  [`tools/dt_files.py`](../tools/dt_files.py) (`python dt_files.py get machines/hooklift.toml`). See
  [GAME_FILES.md](GAME_FILES.md) for what each file does.
- Python 3.8 or newer for the tools in [`tools/`](../tools).

## 2. The folder

A mod is a folder in `Dirt Town\mods\`. Its name is the mod's id: keep it short, lower case, no spaces
(`my_truck`). It also names the mod's settings file, `mod_configs\my_truck.ini`.

```
Dirt Town\mods\my_truck\
  mod.toml                              what the mod is (step 3)
  README.txt                            for players (never handed to the game)
  machines\hooklift_mytruck.toml        game files, by the same path as in the game's data
  machines\hooklift_mytruck.mesh
  ui\machines\hooklift_mytruck.jpg
```

While you work, edit the files right there and restart the game to see changes. A folder whose name starts with `_`
or `.` is parked (not loaded): handy for keeping a copy.

## 3. mod.toml

The smallest one:

```toml
name = "My truck"
version = "1.0"
loader = "2.0"
```

A fuller one:

```toml
name = "My truck"               # shown on the spawner's tags and in the log
version = "1.0"
author = "you"
description = "A tri-axle dump truck."
loader = "2.0"                  # the oldest loader your mod works with
enabled = true                  # false: not loaded (players can use this to turn it off)
needs = ["machines/hooklift_mytruck.mesh"]   # skip the mod (and log it) if one of these is missing
```

Put these top-level keys first, before any `[[catalog]]`, `[[setting]]` or `[[site_edit]]` block. The file must be
valid TOML: if it is not, the log says which line, and the mod's files are not used.

## 4. Replacing and adding game files

Every file in your mod folder is handed to the game in place of the game's file with the same path, except
`mod.toml`, `README.txt` / `README.md`, the `docs\` folder and `.dll` / `.zip` files at the top.

```
mods\my_truck\props.toml                    replaces the game's props.toml
mods\my_truck\ui\machines\dozer.jpg         replaces the dozer's store picture
mods\my_truck\machines\hooklift_mytruck.toml   adds a file the game did not have
```

How to find a path: `python dt_files.py list` prints every file of the game with its path, and
`python dt_files.py get <path>` copies it out to start from. Or start the game once with the loader, play a little,
and open `mods\modloader.log`: every file the game reads is listed once as `read <path>`, for example
`read machines/dozer.toml`. Use that path in your mod.

The other layout, for mods that are only files: put them in an `override\` folder instead
(`mods\my_map\override\props.toml`). A mod with an `override\` folder gets only that folder served; it may still
have a `mod.toml` for its name, `needs`, settings and rows.

If two mods give the same file, the one whose folder name sorts last wins and the log says `CONFLICT`. Use names of
your own for new files (`machines/hooklift_mytruck.toml`, not `machines/truck2.toml`), so two mods never collide.

The example in [examples/data_mod](../examples/data_mod) replaces one picture.

## 5. Adding a machine to the store

A new machine is a **variant** of one of the game's classes (`hooklift`, `tractor`, `excavator`, `dozer`, ...): it
works like that class (its physics, controls and panel) with its own model, numbers and name. Here a dump truck built
on the hook truck:

**a) The machine's file**, `machines/<class>_<kind>.toml`: here `machines/hooklift_mytruck.toml`. Start from a copy
of the class's own file (`python dt_files.py get machines/hooklift.toml`, then rename it) and change what you need.
Keep `[mesh] file = "hooklift.mesh"` to use the stock model, or point it at your own (see [MODELS.md](MODELS.md),
and ship its `.walk.toml` next to it):

```toml
[mesh]
file = "hooklift_mytruck.mesh"
```

**b) The row**, in `mod.toml`:

```toml
[[catalog]]
name = "hooklift_mytruck"       # the row name: unique; machines of it are named hooklift_mytruck, hooklift_mytruck_2...
display = "My truck"            # what players see
class = "hooklift"              # the game class
kind = "mytruck"                # -> machines/hooklift_mytruck.toml (must be in your mod)
type = "machine"                # the spawner's Machines tab
price = 185000                  # in the store at this price (leave it out: spawner only)
tagline = "Tri-axle dump truck."   # the line under its name in the store
```

**c) The store picture**, `ui/machines/hooklift_mytruck.jpg` (640 x 480 like the game's). Without one, the store
shows the class's picture.

That is all. With the mod installed:

- the truck is in the **store** at its price;
- it is in the **F10 spawner**, Machines tab, under "From mods" with your mod's name on a tag;
- once you own one, the forward station's **board** lists it;
- it can be spawned on **every map** (the loader adds the row to `ship.toml` for you) and it is kept in **saves**;
- it gets its **own spec**, so the stock hook truck on the same site is untouched.

Useful extras on a row:

| key | what it does |
|---|---|
| `voice = "hauler"` | another engine sound from the game's `audio.toml` (here the big hauler's diesel) |
| `voice_turbo = 2.0`, `voice_gain = 1.15` | the turbo whistle and the loudness, as factors |
| `voice_spool = 1.1` | the turbo's spool time, in seconds |
| `carried = "tipper"` | hook truck: the class of the box it starts with |
| `dump_only = true` | hook truck: the arm stays locked, the body only tips (a dump truck) |
| `lift_axle_up = true` | hook truck: starts with its pusher axle raised |

Moving parts come from part names in your model: `hh_steer` (steering wheel), `hh_needle_rpm`, `hh_needle_speed`
(gauge needles), `hh_stage1`..`hh_stage9` (telescopic hoist stages between the rams), and on a tractor `tandem_fl`,
`tandem_fr`, `tandem_rl`, `tandem_rr` (a drawn tandem that follows the physics rear wheels). The Long-hood dump
truck and the Long-hood tractor use all of these: their `mod.toml` files are good examples.

A row whose `class` is not its name (`tractor_haul` is a `tractor`) also makes that class spawnable on every map,
so the spawner can bring "another one" by class.

## 6. Attachments and loose boxes

An attachment is a row with `type = "attachment"`: it shows in the spawner's Attachments tab and the store.

```toml
[[catalog]]
name = "ctl_grade"
display = "CTL grading bucket"
class = "planing_bucket"
kind = "ctl"                    # -> machines/planing_bucket_ctl.toml
type = "attachment"
price = 2400
tagline = "Low-profile grading bucket."
```

A **loose box** is a hook-truck box (a `tipper`) that can be spawned on its own, for example a second dump body:

```toml
[[catalog]]
name = "tipper_mytruck"         # its file is machines/tipper_mytruck.toml
display = "My truck's dump body"
type = "attachment"
loose_box = true
box_prefix = "mytrbox_"         # exactly 8 characters
```

Any tipper-class box whose name holds the prefix's first 4 characters (`mytr`) loads `machines/tipper_mytruck.toml`.
A hook truck's own box is named after the truck (`hooklift_mytruck_tipper`), so choose 4 characters that are also in
your truck's row name, and the truck's own box gets your file too. At most 16 loose boxes from all mods.

## 7. Trailers

A trailer is built on one of the game's trailer classes (`bale_trailer`, or `trailer`, the tipping trailer) with a
spec of its own: its own frame, wheels, shapes and mesh, the class's behaviour.

**a) The trailer's file**, any name, for example `machines/lowboy.toml`. Its top-level `name` is the class it is built
as, and it needs a `[frame]` with an `eye` (the hitch point):

```toml
name = "bale_trailer"
[frame]
mass = 7500
eye = [0.0, 1.45, 12.4]
# ... the rest as in the class's own trailer file ...
[mesh]
file = "lowboy.mesh"
```

**b) The row**:

```toml
[[catalog]]
name = "lowboy"                 # at most 8 characters, or the spawner cannot spawn it
display = "Lowboy trailer"
class = "bale_trailer"
type = "towed"                  # the spawner's Trailers tab
trailer = "lowboy.toml"         # machines/lowboy.toml
price = 65000
tagline = "Gooseneck low-loader with folding ramps."
# water_tank = true             # the loader's water tank: fill from a pond, spray it out
```

The loader adds your file to `machines/tractor.toml`'s list of trailers and makes the class spawnable on every map;
machines named `lowboy` or `lowboy_N` get your spec. The game's tractor class is the one that tows trailers. Heavy
Haul (lowboy, flatbed, end dump, tanker) is the full example.

The row name is the trailer's **name**, not a kind the game knows. The game spawns a trailer as its class
(`bale_trailer`), and the name is what makes it yours. The F10 spawner does this right. If you write code or a tool
that spawns machines, ask for the class as the kind and give the row name (or `<row>_<N>`) as the machine's name.

The trailer classes' stock models are not in the game's data, so a trailer mod ships its own `.mesh` and
`.walk.toml` ([MODELS.md](MODELS.md)).

## 8. Sites (maps)

Put a site in `sites\<site>\`:

```
mods\my_map\
  mod.toml
  sites\my_map\my_map.toml     the site, as the game's editor saves it
  props.toml                   (if your map needs props of its own)
```

At start the loader copies the files in `sites\my_map\` into every player profile's sites folder
(`%APPDATA%\Dirt Town\<player id>\sites\my_map\`), so the site shows in the game's site list. A newer copy in your
mod replaces the player's copy; a copy the player saved later in the editor is kept. When your mod is removed, the
unchanged copies are taken out again at the next start. Players' saves are never touched.

Machines for a map: put new machines in `[[catalog]]` rows (step 5), not as rows in the site file. Catalog rows work
on every map and do not collide with a map's own machines.

Cedar Creek is the full example (a site plus its own props).

## 9. Editing a game file instead of replacing it

When you only need to change a line or two of a big game file, edit it instead of shipping a whole copy (so your mod
keeps working when the game changes the rest of the file, and two mods can edit the same file):

```toml
[[site_edit]]
file = "machines/dozer.toml"    # the data path
find = "mass = 12000"           # must occur exactly once in the file
replace = "mass = 14000"

[[site_edit]]
file = "shop.toml"
append = """
[some_row]
price = 1000.0
"""
```

Edits are applied in memory to the game's file (or to another mod's replacement of it), in the order the mods sort.
If the `find` text is not there exactly once, that edit is skipped and the log says so. (The example values above
are made up: copy the exact text from the game's file.)

## 10. Settings for players

Give players settings in a file they can edit, `mod_configs\<your folder>.ini`, with `[[setting]]` rows:

```toml
[[setting]]
name = "raise bed"
default = "Up"
help = "Hold to raise the bed."
```

The loader writes the file the first time the game starts with your mod, and adds new rows from later versions
without touching what the player changed. Settings are read by code mods (`ml->Setting`, `ml->KeyHeld`...): a data
mod has nothing that reads them, so it usually needs none. Never put a `mod_configs` file in your zip.

## 11. Packing it as a zip

Zip it so that the zip holds `mods/<your folder>/...`:

```
MyTruck_1.0.zip
  mods/my_truck/mod.toml
  mods/my_truck/README.txt
  mods/my_truck/machines/...
  mods/my_truck/ui/machines/...
```

Players can then either drop the zip into `mods` as it is, or open it and drag its `mods` folder into the game
folder. Both give `mods\my_truck`. Use a normal zip (Windows' "Send to > Compressed folder", 7-Zip's zip with
Deflate): no passwords, no other packing methods.

Leave out: `version.dll` (the loader is its own download), any `mod_configs` files, build leftovers, backups.
Include: a `README.txt` saying what the mod does, that it needs the Dirt Town Mod Loader 2.0, and the game build you
tested it on (the second line of `mods\modloader.log`).

## 12. Testing

1. Start the game and open `Dirt Town\mods\modloader.log`. Look for:
   - `mod folder ...my_truck` - the loader found your mod;
   - `kit mod My truck 1.0: 5 file(s), 0 site edit(s), 1 catalog entry, 0 exe patch(es)` - your files and rows;
   - `catalog hooklift_mytruck skipped: ...` - a row that was not used, and why;
   - `CONFLICT` - another mod gives the same file;
   - `override machines/hooklift_mytruck.toml -> ... (ok)` - the game read your file.
2. Load a site, press F10, find your machine under "From mods" and spawn it with Bring to me.
3. Check the store, save, load the save.
4. Try it with your mod's zip, not only the folder: drop the zip into `mods` (and move the folder out, or the folder
   wins).
5. If a message box comes up, read it: it shows once per problem. Delete `mods\modloader_notices.txt` to see the
   messages again.

## 13. Common mistakes

Every log line that means something went wrong, with the fix, is in [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

- **Files at the top of the zip with no `mod.toml`.** A zip (or folder) needs a `mod.toml` or an `override\` folder,
  or the loader does not know it is a mod.
- **The `kind` file is missing or misnamed.** `class = "hooklift"` and `kind = "mytruck"` need exactly
  `machines/hooklift_mytruck.toml` in the mod. The log says `catalog ... skipped: machines/<class>_<kind>.toml is
  not in the mod`.
- **A row without `display`**, or a row name another mod uses already.
- **A trailer row name longer than 8 characters**: the spawner cannot spawn it.
- **Too many rows**: 24 from all installed mods together.
- **A TOML error** (a missing quote, a key after a `[[catalog]]` block that was meant for the top): the log names the
  line.
- **A `find` text that is not there exactly once.**
- **Shipping `version.dll` or a `mod_configs` file.**
- **Testing machines on a build the loader is not made for.** Machines from mods need the loader's build; the loader
  says so once.
- **A `game = [...]` line on a mod that does not need it.** Leave it out unless your mod brings its own addresses:
  with it, your mod stops loading at the next game update even when a loader update would have covered it.
- **Two copies of the mod**, a folder and a zip with the same mod: the folder is used, and your new zip is not.
- **A file named like the stock one** (`machines/hooklift.toml` instead of `machines/hooklift_mytruck.toml`): it
  replaces the stock machine's file and changes every one of them.
- **A model changed, its walk file not.** The game then ignores the walk file. Run
  `python dt_walk.py check mods\my_truck\machines` before you pack.
