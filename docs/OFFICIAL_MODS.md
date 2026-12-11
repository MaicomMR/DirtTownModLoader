# The game's own mods, and moving a machine mod to them

Since build **0.1.0 d688fe6ae923** (staging, 2026-12-07) Dirt Town loads mods itself: machines, trailers and
attachments, from `%APPDATA%\Dirt Town\<your Steam account number>\mods\<folder>\mod.toml` (`format = 1`). The
developers' guide and packer come in their own zip, `dirt-town-mods.zip`.

> **Where to get `dirt-town-mods.zip`:** it is not on Steam, Nexus or in the game folder, and the game's MODS page
> does not link it. The developers post each new one as an attachment in the official Dirt Town Discord's
> modding announcements channel, together with the staging build it is made for. Take the newest one there. It is
> a kit for mod makers (guide, examples, packer); players don't need it to play mods.

This page compares that format with the loader's, lists the
game's limits, and says how to move a loader machine mod over. Always work from the newest zip: its `README.md` is
the full reference, this page is a summary.

- [What goes where now](#what-goes-where-now)
- [How close the two formats are](#how-close-the-two-formats-are)
- [One zip for both](#one-zip-for-both)
- [What changed in 0.2.0](#what-changed-in-020)
- [The game's limits](#the-games-limits)
- [The chase camera: `[camera]`](#the-chase-camera-camera)
- [Moving a machine mod, step by step](#moving-a-machine-mod-step-by-step)
- [dt_glb.py](#dt_glbpy)
- [Things the game's format does not do (yet)](#things-the-games-format-does-not-do-yet)

## What goes where now

| you make | on 9b728dc85f75 (public) | on d688fe6ae923 and later |
|---|---|---|
| a machine, trailer or attachment | the loader: `[[catalog]]` in `mod.toml` | the game's own format (`official` folder) |
| a map, data tweaks, textures, file overrides | the loader | the loader |
| a code mod (a DLL: menus, cameras, effects) | the loader | the loader |

The loader (2.1.0 and later) does both: on a game with its own mods it copies each mod's `official\<folder>\` into the game's
mods folder and leaves that mod's loader version out; on 9b728dc85f75 it loads the loader version as before.

## How close the two formats are

| | the loader (`[[catalog]]`) | the game's format (`format = 1`) |
|---|---|---|
| where | `<game>\mods\<mod>\` (or the zip) | `%APPDATA%\Dirt Town\<account>\mods\<folder>\`, no subfolders |
| manifest | `mod.toml`: `name`, `version = "2.1"`, `[[catalog]]` rows | `mod.toml`: `format = 1`, `id`, `name`, `author`, `version = 210` (an integer), `[[item]] id / file` |
| what a machine is | a stock class (`hooklift`, `trailer`, ...) with its own spec file `machines/<class>_<kind>.toml` | generic: `[[body]]` boxes, `[[joint]]` hinges and sliders with rams, `[[axle]]` and `[tyres]`, `[tracks]`, `[drive]`, `[[control]]` |
| model | `.mesh` (DIGM version 2) | the same `.mesh`, packed from a GLB by the game's `mod_build.py` |
| materials | slots 0 to 11, we use 10 (baked colour) and 11 (mirror) | the same slots by name, but a mod's GLB may use only paint, trim, rubber, steel, dark, glass, lamp, beacon, baked and mirror (no bark or leaf); `paint:deck` puts a primitive in paint area `deck` |
| parts | parts with a pivot relative to the parent | GLB nodes with a translation relative to the parent: the same numbers |
| wheels | each wheel its own part (`wheel_fl` ...) | one wheel node, drawn at every wheel (built as the left one) |
| towing | `trailer = "<spec>.toml"` with `[frame] eye` | `[hitch] standard = "drawbar"` on the truck, `[[mount]] standard = "drawbar"` on the trailer with `reach`, `reach_y`, yaw/pitch/roll limits |
| tyre pressure | `pressure` in kPa | `pressure` in kPa |
| the store | `price`, `tagline`, picture `ui/machines/<row>.jpg` | the forward station's Vehicles / Trailers tabs, picture `<item id>.jpg` beside the item |
| engine sound | `voice = "hauler"` (another stock engine) | none from the game: `[[sound]]` wav files played by a `[render]` Luau script |
| behaviour | a code mod (C++ DLL) on the loader's events | Luau scripts: `[script]` `step(dt)` and `[render]` `render(dt)`, the `machine.*` API |
| anti-tip | `anti_tip = true` in the row | in the script: torque on the frame body (see below) |
| multiplayer | every player the same files | every player the same mods; the game compares content codes and says which differ |

So we were close: the same mesh format and material slots, the same drawbar ideas (eye, reach, limits, recovery
points, tyre pressure). The big change is that the game's format describes the machine itself instead of borrowing
a stock class, so there is no hidden class behaviour to fight.

## One zip for both

Our vehicle zips carry both versions:

```
mods/heavy_haul/mod.toml                  the loader version (9b728dc85f75)
mods/heavy_haul/machines/...
mods/heavy_haul/official/heavy_haul/      the game's format (d688fe6ae923 and later)
    mod.toml  tractor_haul.toml  tractor_haul.mesh  tractor_haul.jpg  ...
```

- With the loader: drop the zip in `<game>\mods`. On a game with its own mods the loader copies
  `official\heavy_haul` to the game's mods folder (with a `.modloader` note in it, which the game ignores), updates
  it when the zip changes and takes it away when the zip goes. A folder of the same name that the loader did not
  make is never touched.
- Without the loader: copy `mods\heavy_haul\official\heavy_haul` into the game's mods folder by hand.

Rules of the copy (they are in the loader's `mod_dirs.cpp`):

- The outer `mods/<mod>/mod.toml` must be there (a `name` line is enough). Without it the `official` folder is not
  copied.
- On a game with its own mods, a mod with an `official` folder is handed to the game whole: the loader then loads
  nothing else from that mod folder (no DLL, no files, no `[[site_edit]]`, no settings). Put code and file parts that
  should also run on staging in a second mod folder.
- Each folder in `official\` that has a `mod.toml` is copied, to every player profile's mods folder. Only the files
  directly in it are copied: the game reads no subfolders.
- If the game's mods folder does not exist yet, the game makes it on its first start: start the game once more.

## What changed on staging 2026-12-10: wheels and articulated steering

The developers' new staging build (2026-12-10) keeps **format 2** and adds to it, so every format 2 mod still loads.
Its kit (`dirt-town-mods.zip`, 15.4 MB) has a second example, `articulated_hauler`, the game's six-wheeled rock truck.

- **Wheels:** `[wheels]` (tyre, strut and soil figures), `[[axle]]` (16, a mirrored pair on a body, `strut` or
  `tyre` mount) and `[[bogie]]` (8, walking beams over two axles). A machine rolls on tracks or on axles, and the
  axles stand on exactly two lines.
- **`[[wheel_drive]]`:** gears, brakes and parking brake; the engine on it has no governor. One drive a machine.
- **Articulation:** `[[joint]] kind = "articulation"` with two axes. A motored axis (`hz`, `damping`) is turned by
  a `[[steer]]` (`held = true` gives the game's steering-return feel); a free axis may have a `[[roll_spring]]`.
  The wheels themselves don't steer yet ("It will be in the next patch", the developers said).
- **Beds:** a body's `hopper` shape and `bears = true`, a `[[container]]` that carries and sells a load, a chain
  `[[tailgate]]`, a ram's `load` (its inertia grows with the bed's load) and `revs`.
- Also new: `inertia_box` as a list of boxes, a hull's `nose` chamfer, body-wide `grains`, `[warning_light]`,
  `[[tell_tale]]`, `[[bed_voice]]`, `[[jolt_voice]]`, `[[drive_voice]]`, and WAVs up to 4 MB.
- State slots: the 32 now count 2 for each articulation and 2 for each bogie. Saves and other players' games carry
  steer, roll, beams, tailgate and hitch.

The loader copies these mods as it did before (format 2). Run `tools\dt_check.py` on yours before you start the game.

## What changed in 48a77946f76f: mod format 2

Staging build **0.2.0 48a77946f76f** (Steam build 27267753, 2026-12-09) came with a new `dirt-town-mods.zip`, and
the game's own mods are now **format 2**. The game refuses every format 1 mod with
`mod.toml: written for mod format 1, this game reads 2`: their item files have to be written again.

- **A machine is rows that pass signals.** An item file is a few rigid bodies on joints, and one row for each part
  the machine has: `[[seat]]`, `[[engine]]` (with a governor), `[[control]]`, `[[filter]]` (the travel mix),
  `[[pump]]`, `[[ram]]`, `[[track_pair]]`, `[[hydrostatic_drive]]`, `[[grade_hold]]`, `[[hitch]]`,
  `[[recovery]]`, `[model]` with `[[lamp]]`, `[wipers]`, `[exhaust]`, `[[key_fob]]`, `[[driver]]`, `[[screen]]`
  and `[[light_bar]]`, and the voices `[[engine_voice]]`, `[[pump_voice]]`, `[[track_voice]]`, `[[klonk]]` and
  `[[horn]]`. A row reads another row's output by name, `"blade_lift.value"`, `"drive.push"`.
- **Gone:** `[tyres]`, `[[axle]]`, `[joint.ram]`, `[[mount]]`, `[seat]`, `[camera]`, `[tracks]`, `[drive]`,
  `[[bucket]]`, `[[intake]]`, `[[outlet]]`, `[mesh]`, `[paint]`, `[[cylinder]]`, `[[link]]`, `[[rocker]]`,
  `[[sound]]`, `[script]` and `[render]`.
- **Not possible yet in format 2:** wheels and tyres, trailers and attachments (a machine without a seat is not at
  the station, and nothing carries or tows it), more than one track pair. One of each: seat, engine, pump, drive,
  grade hold, hitch, screen. So the heavy haul truck, its trailers and the long-hood dump truck **cannot** be made
  in format 2 yet; a tracked machine can.
- **Three scripts:** `[scripts] step`, `render` and `cab`, each in its own Luau state, and `[tune]` figures every
  script reads as `tune.<name>`.
- **Models:** `[model]` (was `[mesh]`) with `axes`, `offset`, `inside` (the cab's parts), `lit`, colours and
  `[model.paint]`; new optional files beside it: the **far copy** (`.coarse`, `tools/mod_coarse.py`), the **walk
  surface** (`.walk.toml`, `tools/mod_walk.py`) and the **rig** (`.toml`: belt shoes, track wheels, cylinders,
  hoses). The packer `tools/mod_build.py` is unchanged.
- The example is the game's own crawler dozer, written as a mod.

What the loader does about it (2.3.1):

- It reads the format the game takes from the game itself (the number in its own refusal line), and copies only the
  `official\` folders whose `mod.toml` has that `format`. A folder of another format is not copied, and a copy of it
  the loader made before is taken out of the game's mods folder, so the MODS page does not fill with refusals. The
  player is told once which mods carry machines in an older format.
- A mod can carry one folder per format, `official\<id>_f1\` and `official\<id>_f2\`, with the same mod id in
  each: on every build only the one the game reads is copied, so the same zip works on d688, 6567 and 48a7.
- A mod whose `official\` folders are all of another format is loaded as a loader mod (its DLL, files and
  settings still load; its machines do not).
- The loader's Luau libraries (`loader`, `world`, `terrain`) are in all three of a format 2 item's scripts. See
  [LUAU.md](LUAU.md#format-2-step-render-and-cab).

## What changed in 0.2.0

Staging build **0.2.0 6567e33bb70c** (2026-12-08) came with a new `dirt-town-mods.zip`:

- **Bigger models:** a packed `.mesh` may be 16 MB (was 4 MB), with up to 1024 parts and 2048 primitives (was 256
  and 1024). The packer now refuses an oversized mesh before it writes anything, so the old one stays.
- **More moving parts:** up to 33 bodies and 32 joints (was 11 and 10), and up to 4 outlets a machine.
- **No more "ten figures":** the old rule that a machine streams at most ten figures to other players (one a joint,
  five an outlet, two or four for the seat) is gone. The limits above are all there is.
- **`[camera]`:** a mod machine can set how its chase camera stands (below).
- `machines.front_end` is no longer one of the hold controls a `[[control]]` can be `like`.

Mods made for d688fe6ae923 load on 0.2.0 unchanged: every old limit is inside the new ones.

## The game's limits

From the 0.2.0 guide. The game refuses the whole mod, with the reason in its log, when one is broken.

| what | at most |
|---|---|
| `mod.toml` | 64 KB |
| an item file (`.toml`) | 256 KB |
| a script (`.luau`) | 64 KB |
| a sound (`.wav`) | 2 MB |
| a packed model (`.mesh`) | 16 MB |
| parts in a model | 1024 |
| primitives in a model | 2048 |
| paint areas | 32 |
| triangles in the `mirror` slot | 4096 |
| bodies (`[[body]]`) | 33, the first is the root |
| joints (`[[joint]]`) | 32, each body but the first hangs from exactly one |
| outlets (`[[outlet]]`) | 4 a machine, 1 an intake |
| a node's name | 31 bytes |
| a node from its parent | 20 m |
| items in one mod | 1 to 32 |
| mods the game loads | 256 (the last ones by mod id are refused) |
| ids (mod, item, body, joint, control, sound) | 1 to 32 of `a-z 0-9 _`, starting with a letter, not ending in `_` and digits, not one of the game's own machine words (`bucket`, `rock` ...) |
| a machine's own `[[control]]`s | 32 (the seat's lever words `lift`, `tilt`, `slew`, `reach`, `outlet` come on top) |
| `[[sound]]`s | 8 an item; all of a mod's sounds together about 87 s |
| a picture (`<item id>.jpg`) | 2 MB and 2048 px a side, baseline JPEG |

### Files and rules in short

- **Sounds:** mono 16-bit PCM WAV, 8000 to 96000 Hz, 0.05 to 10 s. The game plays them at 48000 Hz. A loop must run
  round with no seam.
- **Pictures:** `<item id>.jpg` beside the item, 640 x 480, baseline (not progressive) JPEG. The station crops it
  wider than 4:3, so keep the machine in the middle. A bad picture never refuses the mod: the card is drawn plain.
- **Models:** no textures. Colour is the vertex colour under a slot name. No node scale. Every closed piece wound
  outward. The guide's "Models" section has the full list.
- **Loading:** mods are read once, when the game starts. A change while it runs is read at the next start.
- **The station:** mod machines are free; every player owns every loaded mod's machines. A machine with neither a
  seat nor a mount (a pallet) is not offered at the station.
- **Scripts** run in a sandbox with a time budget for each call and at most 4 MB of memory. A script that errors or
  runs over is stopped for good, with one line in the game's log; the machine goes on without it.
- **Towing:** a seat with a `[hitch]` uses the game's Attachment control (T, the pad's B), so give your own controls
  other keys.
- **Multiplayer:** every player needs the same mods, file for file; the MODS page shows each mod's content code. A
  join is refused when they differ. Nothing is downloaded for you.

## The chase camera: `[camera]`

New in 0.2.0. It needs a `[seat]`. Without it the machine gets the game's own chase camera.

```toml
[camera]
distance_scale = 1.3      # 0.2 to 3: times the game's chase distance, parked and at speed (over 1 for big machines)
set = "work"              # "work" stands higher over the machine; "drive" stands lower and tilts with the ground
speed_full = 10           # 1 to 60 m/s: the speed at which the camera has moved to its place at speed
elevation_offset_deg = 0  # -30 to 30: degrees added to the set's elevation
```

The player's own zoom (50 to 125 %) still works on top, a towed trailer adds its length, and the cab view is not
changed. The helicopter example in the zip uses `distance_scale = 1.3` so the rotor stays in the frame.

## Moving a machine mod, step by step

1. Read the game's guide (`README.md` in its mods zip) once, all of it: ids, bodies, joints, axles, the drive and
   the controls each have rules the game checks when it loads the mod, and it refuses the whole mod with a reason in
   its log (`%APPDATA%\Dirt Town\<account>\log\run.*.log`, lines starting `mod:`).
2. Make the GLB from your `.mesh` with `dt_glb.py` (below): one wheel node, the parts that move as their own nodes,
   empty nodes for link and cylinder pins.
3. Write the item file from your spec: masses and sizes from your `machines/<class>_<kind>.toml`, boxes for each
   body (keep them simple: the game collides with the boxes, the mesh is only drawn), the axles where your wheels
   stand (axle `x` must be 0: duals become one wide tyre).
4. `python -I tools/mod_build.py <folder>` from the game's mod kit (the game's packer; it needs Python 3.11 or
   newer, our own tools need 3.8) packs every GLB into its `.mesh` and refuses what the game
   would refuse.
5. Put the folder in the game's mods folder and start the game: the MODS page lists it, or says why not. The
   machines are on the forward station.
6. Keep the same item ids as your loader rows, so players see the same names.

Things we learned making ours (Heavy Haul, the dump truck, the track loader):

- `steer`, `attachment` and `script` are refused as control ids. `lift`, `tilt`, `slew`, `reach` and `outlet` are
  the seat's own levers: a ram on one needs a `[[control]]` with that id. `like` takes a game control id such as
  `machines.lift` or `player.jack`. Name your steering control `turn` and write `[drive] steer = "turn"`.
- A wheel node: at the root, not turned, nothing under it, built as the left wheel, its reach within 5 % of the
  tyre radius and no wider than 0.55 x the tyre width either side of its origin.
- At most 33 bodies and 32 joints since 0.2.0 (11 and 10 on d688fe6ae923). Plan the bodies first: every moving
  part that collides is a body, every body but the root needs a joint.
- A `[[cylinder]]` rod must reach its barrel at every position: a multi-stage telescopic hoist cannot be one. Draw
  it as two `[[link]]`s (one on the frame, one on the bed) instead.
- `body:torque` is capped at 4 x the weight x 5 m. Anti-tip: measure the roll against the ground's normal from the
  wheels in contact, help back toward it past a few degrees, more with a heavier load, and fade out past 30 to 45
  degrees so a real roll still happens.
- `body:contacts()` returns nothing on its very first call.
- A `.mesh` is capped at 16 MB since 0.2.0 (4 MB on d688fe6ae923). A model that only fits the new cap will not load
  on d688fe6ae923, which no Steam branch has any more.
- The game gives a mod no engine sound. A short mono 16-bit loop at idle and one at work rpm, cross-faded by rpm
  in a `[render]` script, sounds right.

## dt_glb.py

`tools/dt_glb.py` turns a `.mesh` (ours or the game's) into a GLB shaped for the game's packer.

```
python dt_glb.py truck.mesh truck.glb --wheel wheel_fl --drop "wheel_??" --drop "chain_*"
python dt_glb.py dump.mesh dump.glb --merge hoist_lo=ram_stage0,ram_stage1,ram_stage2 --node hoist_base=frame@0,1.45,11.05
```

| option | does |
|---|---|
| `--drop PATTERN` | leaves out parts (and their children) whose name matches |
| `--merge NEW=A,B,C` | joins parts into one |
| `--parent CHILD=PARENT` | hangs a part from another, where it stands |
| `--rename OLD=NEW` | renames a part (a `[[body]]` mesh, a link) |
| `--wheel PART[=NAME]` | makes PART the wheel node: at the root, unturned, nothing under it |
| `--node NAME=PARENT@X,Y,Z` | an empty node, a pin for a link or cylinder |
| `--keep-empty` | keeps parts with no triangles |

In Python, `dt_glb.Model` does the same and more (`reframe` a part around a pin, `world`, `children`), which is how
our own build scripts make every official item from the loader models.

## Things the game's format does not do (yet)

Our wish list for the developers, from making our machines in it:

- a fifth wheel (a semi-trailer resting on the tractor), not only drawbars;
- multi-stage telescopic cylinders;
- a tyre's load rating apart from its pressure;
- axles off the centre line (duals);
- engine sounds for mod machines;
- the reserved control ids listed in the guide.
