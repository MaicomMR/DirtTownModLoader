# How the Dirt Town Mod Loader works

This page is for the curious and for people reading the source. Players do not need any of it: see the
[README](../README.md). Addresses below are offsets into `dirttown.exe` build 0.1.0 9b728dc85f75 (the `public` branch;
staging was the same build until 2026-12-07) unless said otherwise.

## Contents

- [How it gets loaded](#how-it-gets-loaded)
- [What happens at start](#what-happens-at-start)
- [Mod folders and zips](#mod-folders-and-zips)
- [Data overrides](#data-overrides)
- [mod.toml mods: files, site edits and catalog rows](#modtoml-mods-files-site-edits-and-catalog-rows)
- [Sites](#sites)
- [The game's own mods: the official copy](#the-games-own-mods-the-official-copy)
- [Code mods](#code-mods)
- [The engine changes (one game build)](#the-engine-changes-one-game-build)
- [The spawner (F10)](#the-spawner-f10)
- [Events for code mods](#events-for-code-mods)
- [Settings: mod_configs](#settings-mod_configs)
- [On screen](#on-screen)
- [One loader for every mod](#one-loader-for-every-mod)
- [Messages to the player](#messages-to-the-player)
- [The log](#the-log)
- [Developer files: kit_cmd.txt and kit_boxnames.txt](#developer-files-kit_cmdtxt-and-kit_boxnamestxt)
- [Source map](#source-map)

## How it gets loaded

`dirttown.exe` imports `version.dll`. Windows looks for a DLL in the program's own folder before `System32`, so a
`version.dll` placed next to the game is loaded instead of the system one. The loader then:

1. loads the real `C:\Windows\System32\version.dll` and forwards all 17 of its functions to it (`src/version.def`),
   so nothing that uses them notices a difference;
2. sets up overrides, installs sites, applies the engine changes and loads code mods, as described below;
3. writes `mods\modloader.log`.

It also exports three functions of its own: `ModLoaderApi` (the code mods' API, `sdk/modloader.h`),
`ModLoaderNoticeBottom` and `ModLoaderVersion`. The loader links only `KERNEL32`, `USER32` and `BCRYPT` (the
last for the SHA-256 of the exe in the build message), with the static C runtime.

## What happens at start

All of this runs in the loader's `DllMain`, before the game's own code starts (`src/loader.cpp`):

1. create `mods\` if needed and open `mods\modloader.log`;
2. make the list of mod folders, unpacking changed zips (`mods::Prepare`, `src/mod_dirs.cpp`);
3. look for a newer copy of the loader in `mods\*\loader\version.dll` (see
   [One loader for every mod](#one-loader-for-every-mod)), then queue the one-time messages;
4. set up the code mods' API table (`ml::Init`);
5. collect the files in every mod's `override\` folder (`ScanMods`);
6. read every `mod.toml`: its files, `events`, `[[setting]]` rows, `[[site_edit]]` and `[[catalog]]` rows
   (`kit::LoadMods`, `src/kit.cpp`); build the edited copies of game files in `mods\.cache\`;
7. write or extend the `.ini` files in `mod_configs\` (`cfg::Init`, `src/mod_config.cpp`);
8. copy sites into the player profiles (`InstallSites`);
9. hook the game's file reader, if there is anything to override;
10. apply the engine changes when the exe is the build they are for (`kit::PatchGame`);
11. start a thread that loads the code mods' DLLs.

## Mod folders and zips

Every part of the loader reads one list of mod folders, `mods::Dirs()`, made first thing at start
(`src/mod_dirs.cpp`):

- every folder in `mods\` whose name does not start with `_` or `.` (those are "parked");
- every `mods\*.zip` (not parked), unpacked once to `mods\.unpacked\<zip name>\`, with the zip's file times.
  `mods\.unpacked\<zip name>.stamp` keeps the zip's size and time and the mod folders found in it, so a zip is
  unpacked again only when it changes, and its unpacked copy is deleted when the zip is gone;
- minus mods whose `mod.toml` says `enabled = false`, or `loader = "x.y"` newer than this loader, and locked
  `mod.dtenc` packs made for another loader.

Which folders inside a zip are mods: each folder that holds a `mod.toml`, an `override\`, `sites\` or `loader\`
folder, or a `.dll` other than `version.dll`, and is not inside another such folder. So all of these work:

```
MyTruck.zip: mod.toml, machines\...                      the mod itself, named after the zip ("MyTruck")
MyTruck.zip: my_truck\mod.toml, ...                      one folder, named after it ("my_truck")
MyTruck.zip: version.dll, mods\my_truck\mod.toml, ...    a zip made to unpack into the game folder ("my_truck")
```

Files outside every mod folder (a `version.dll`, a readme at the top) are not unpacked. The unpacker reads stored
and Deflate entries and zip64; it refuses the whole zip when an entry is password protected, packed with another
method, damaged (size or CRC), or has a path that would leave its folder (`..`, an absolute path, a drive letter).
A zip with no mod folder in it is reported as "made for another loader?". A folder `mods\<name>` beats a zip with a
mod of the same name.

The list is sorted by folder name (case-insensitive). That order decides who wins when two mods give the same file.

## Data overrides

Every data file the game reads passes through one internal function, `ReadFile(const std::string& path, ...)`. The
loader finds it by a byte signature, not a fixed address, and hooks it. For a path under the game's `data` folder,
when a mod has a file at the same relative path, the game is given that file's full path instead, and the game's
own reader loads it from disk. If that read fails, the game's own copy is used.

```
mods\mymod\override\props.toml                 -> replaces data\props.toml
mods\mymod\override\machines\tractor\...       -> adds or replaces machine files
```

Paths are compared in lower case with `/`. If several mods give the same file, the mod whose folder name sorts last
wins (`zz_mymod` beats `mymod`), and the log says `CONFLICT`. Files served from a `mod.toml` mod's own folder (next
section) are added after the `override\` folders, so they win over an `override\` file of another mod. Every data
path the game asks for is logged once (`read <path>`), which is how you find the names to override.

If the signature is not found (the game updated in a way that moved the reader), overrides are off and the log says
so. Code mods still load.

## mod.toml mods: files, site edits and catalog rows

This part (`kit::LoadMods`) started as support for mods made for the Dirt Town Spawn Menu kit, and it is the
format the loader's own mods use today. A mod is a folder with a `mod.toml` and the game files next to it:

```
mods\my_truck\mod.toml
mods\my_truck\machines\hooklift_mytruck.toml     -> the game file machines/hooklift_mytruck.toml
```

The kit's installer rewrites `dirttown.exe` and `data.pack`. The loader leaves both alone and does the same things
at start:

- **Files.** Everything in the mod folder except `mod.toml`, a top-level `README.txt` / `README.md`, `docs\`,
  `loader\` and top-level `.dll` / `.zip` files is served like an override. A mod with an `override\` folder keeps
  the loader's layout instead: only `override\` is served.
- **`enabled = false`** skips the mod. **`needs = [...]`** skips it when a listed file is missing (paths relative
  to the mod folder, or to `override\` when it has one).
- **`[[site_edit]]`** (`file` plus `find` / `replace`, or `append`) and the data side of **`[[catalog]]`** rows are
  applied to the game's file, read from `data.pack` (or from the override in force), and the edited copy is served
  from `mods\.cache\` (rebuilt at every start). If the text to find does not occur exactly once, that edit is
  skipped and the log says so. `data.pack` is never written.
- **A catalog row** adds, as data: `<name> = ["<name>"]` under `[items]` in `ship.toml` (so it can be spawned on
  every map); for a row whose `class` differs from its name, the class too (`tractor_haul` is a `tractor`); with a
  `price`, a `[<name>]` entry in `shop.toml`; the class's picture as `ui/machines/<name>.jpg` when the mod has none.
  A trailer row (`type = "towed"`, `trailer = "<file>"`) appends `machines/<file>` to `machines/tractor.toml`'s
  `[trailer] files` and makes its stock class spawnable on every map.

The TOML reader covers what `mod.toml` files use: strings (all four kinds), numbers, booleans, arrays and
`[[array tables]]`. Plain `[tables]` and inline tables are skipped, unknown keys are ignored. A file that does not
parse is logged (`mod.toml not read: ... (line N)`) and the mod's files, rows and settings are not used.

## Sites

A mod's `sites\<site>\` folder is copied into `%APPDATA%\Dirt Town\<player id>\sites\<site>\` for every player
profile, file by file (the files directly in that folder). A file is copied when it is missing there or the mod's
copy is newer. A copy the player saved from the editor since is newer, so it is kept; a file of the player's own
that would be replaced is kept as `<file>.bak`.

Each site folder the loader fills gets a note, `modloader-installed.txt`: the mod folder it came from, then one line
per file copied (name, size, time). When that mod folder is gone, the copies that are still unchanged are removed at
the next start, so the site leaves the list; files the player changed or added stay. Saves are in the profile's
saves folder and are not touched.

On the very first start of the game the profile folder does not exist yet, so the loader waits for it (up to 5
minutes) on a thread of its own and installs the sites when it appears.

## The game's own mods: the official copy

From staging d688fe6ae923 on, the game loads machines itself from
`%APPDATA%\Dirt Town\<account>\mods\<folder>\` (format 1). The loader finds out by looking for the game's own
`mod: loaded` text in `dirttown.exe` (`GameHasMods`), not by the build id, so it also works on builds it does not
know yet.

At start, for every mod with an `official\` folder (`InstallOfficial` in mod_dirs.cpp):

1. each `official\<folder>\` with a `mod.toml` is copied, files only, into the mods folder of every account folder
   (all-digit names) under `%APPDATA%\Dirt Town\`, with a `.modloader` file in it: where it came from and each
   file's name, size and time;
2. a copy whose `.modloader` already matches is left as it is; one that differs is replaced;
3. a folder of that name without a `.modloader` (the player's own) is never touched: the log says so;
4. a copy whose mod is gone is removed at the next start;
5. the mod is then handed to the game whole: the loader loads nothing else from it.

The log lines are `its machines in the game's own format -> <folder>` and `the game loads its machines itself`.
How to make such a mod: [OFFICIAL_MODS.md](OFFICIAL_MODS.md).

## Code mods

Every `.dll` directly inside a mod's folder is loaded with `LoadLibrary` at game start, in alphabetical order of
path, on a thread of the loader's own, after the loader's `DllMain` has finished. Sub-folders are not scanned, so
helper DLLs can go in a sub-folder. The log says `code mod loaded: ...` or `code mod FAILED to load (error N): ...`.

A code mod binds to the loader with `MLBind()` and subscribes to events: see [CODE_MODS.md](CODE_MODS.md).

## The engine changes (one game build)

The machine features change the game's code in memory. They are made for one build, and the loader checks the exe
before it changes anything:

- **Which game it is.** At start the loader reads the game's build id from its own texts in memory (the 12-hex id
  that sits most often next to the version, `0.1.0` / `9b728dc85f75`) and the Steam branch and build number from
  `steamapps\appmanifest_5275590.acf` (UserConfig BetaKey). Both go on line 2 of the log, and code mods get them
  (`ml->game_id`, `ml->steam_branch`). Mods with a `game = [...]` line that leaves this build out are skipped before
  anything else (mod_dirs.cpp). See [GAME_VERSIONS.md](GAME_VERSIONS.md).
- **The build check.** The build id must be one the loader knows (9b728dc85f75, d688fe6ae923, 6567e33bb70c) and
  `dirttown.exe`'s file size that build's. If not, no engine change is made at all: no catalog rows in the game's
  machine list, no spawner, no code-mod events, no loader line on the main menu. Data overrides, site edits, sites,
  the `official\` copy and code DLL loading still work. When an installed mod has catalog rows or events, a message
  (once per build) says the game was updated, names the mods that are off until a loader update, and says that
  vehicle mods in the game's own format, maps and file mods still work. If another tool changed dirttown.exe on disk,
  verifying the game files fixes it. The exe's SHA-256 goes to the log.
- **Every place is checked.** Each patch site's bytes are compared with what the loader expects before it is
  changed. If a place differs, that feature stays off and the log says which and why.

The kit's code comes from its `dirttown_addons.py` (`src/kit_dec2.h`, not in the public repository). It runs from
memory allocated next to the game, with its jumps and references corrected for that address. The tables were ported
from the kit's build (6681a977bee2) to 9b728dc85f75.

What the engine changes do:

- **Machine variants.** `kind = "..."` loads `machines/<class>_<kind>.toml`, and each variant gets its own spec, so
  stock and variant machines share a site. Tractor variants get their own spec too (the tractor's file loader is
  routed like the kit's eleven others).
- **Catalog rows.** The mods' `[[catalog]]` rows join the game's machine list after the 40 stock rows (no stock row
  moves), for spawning, saves and the editor's spawn list. At most 87 rows from all mods together (the game walks 127 shop rows, 40 of them its own; before 2.2.2: 24).
- **The forward station's board** walks the whole list, not only the first 40 rows (`src/kit_board.cpp`), so mods'
  machines you own are listed and brought out / sent back like stock ones.
- **Mods' machines are their own rows** (`src/kit_bring.cpp`, `KitRowOf`). The game keeps, for every machine, the
  row it came from; for a variant that is the base class (`hooklift`, `tractor`, ...), so "find yours", send back,
  the owned list and the board would count it as the stock machine. The loader answers the mod's row by the
  machine's name (`<row>` or `<row>_N`) at the calls that ask whose a machine is. Saves, the network and the board's
  Equip keep the class. A save keeps the name: with the mod removed the machine loads as its base class, with the
  mod back it is the mod's machine again.
- **Loose boxes.** Every `loose_box = true` row gets its own box (up to 16). The kit's code knew one, its long-nose hook truck's.
  Here each box is spawned as `<box_prefix><tick>` (8 characters, for example `ht75box_`; made from the name when
  missing), and any tipper-class box whose name holds the prefix's first 4 characters loads that row's file
  (`machines/<row>.toml`). Only the box's name counts, never the truck carrying it, so a stock box stays a stock box
  on any truck. Code: `src/kit_thunks.asm`, `KitPickBox` / `KitBoxPrefix` in `src/kit.cpp`.
- **No machine limit** (`mod_configs\mod_loader.ini`, `no machine limit = true` by default). The game refuses a new
  container (bucket, bed, hopper) when the site already has 16. A stub in place of the game's `cmp rax, 15` lets
  the spawn through while a flag is set: always with the option on, and only around spawner loose boxes with it
  off. Containers past the 16th load and save, but hold no dirt.
- **The kit's long-nose hook truck and the stock hook truck never share anything.** The kit's code for it runs inside the hook-truck class's
  own routines (ram pose, body paint) and recognised it by a value in its toml. Here it recognises it by
  identity: the machine's spec must be that truck's own spec object, kept in a reserved slot for `hooklift_w900`. If
  any of this cannot be set up, that code is left out and the log says so.
- **Water tanks** (`src/kit_water.cpp`): a loose box whose prefix starts with `ht75` (the kit's water tank), and any trailer
  row with `water_tank = true`. While you drive the truck or the tractor towing it, a key fills the tank from water
  in reach of its outlet and another sprays it out behind, where the game's water flows; both stop by themselves when
  the tank is full or empty or no water is in reach. The water is changed the way the game's springs do, once per
  tick after them. The keys are in `mod_configs\water_tanks.ini` (Alt+I / Alt+O). Water in a tank is not saved.
- **Trailers of mods** (`src/kit_models.cpp`). The game builds every trailer from the first spec in
  `machines/tractor.toml`'s `[trailer] files` whose `name` is the class, so on its own it would never use a mod's.
  The loader hooks the trailer factory's call of the trailer's init and, for machines named `<row>` or `<row>_N`,
  swaps in the spec with the same `name` and the file's `[frame] eye`. The trailer then behaves like its class
  (`bale_trailer`: frame, rails, rack, jack, bogie, load boxes) with its own shapes, wheels and mesh. The spawner
  spawns a mod trailer as its stock class under the row's name. The game's own order of such a row (the forward
  station's board: bring out a trailer you own) would hand the row's name to the spawn (0x102DDD0) as the kind, and
  the game stops on that ("delivered alone and is no implement kind"). `KitSpawnFix` (`src/kit.cpp`) sees every spawn
  request first: the kind becomes the stock class, an empty name `<row>_<n>`. The same goes for an attachment row
  whose class is another (`class = "excavator_bucket"` under its own name, ordered from the shop): the game builds
  an attachment only when the kind is one of its implement classes. With an order record (request +0x00) the game
  takes the kind from the record's string, so that one is changed too; a class longer than 15 characters goes in
  through the game's own string assign (0x1AFCCD0). The attachment is the game's own one of that class: the game
  keeps one spec per attachment class per site (excavator_bucket: machines/excavator.toml), so a row's `kind` does
  not give an attachment its own size on this build.
- **Rows of another class.** A row whose class differs from its name makes that class spawnable on every map, so the
  spawner can make one by class (another one, or brought to you while seated). This also lets the game's own farm
  tractor spawn.
- **What rides on a machine of yours is yours too.** A hook truck's body gets no owner from the game's spawn; the
  loader claims it with its truck, and every 10 s looks for any such (also in older saves).
- **Row flags** (`src/kit_models.cpp`): `voice = "hauler"` gives a machine another engine voice (the call that sets
  an engine sound's voice is redirected, and `voice_turbo` / `voice_gain` / `voice_spool` scale the synth);
  `dump_only = true` pins a hook truck's lock so its body only tips, and its panel shows a BED row instead of the
  hook rows; `lift_axle_up = true` starts it with its pusher axle raised.
- **Moving parts by name** in a model: `hh_steer` (turned about the column by 14x the front wheel's steer),
  `hh_needle_rpm` and `hh_needle_speed` (240 degrees for 0..3000 rpm and 0..80 mph); `hh_stage1`..`hh_stage9`, the
  middle stages of a telescopic hoist, slid between the posed rams `ram_barrel_l` and `ram_rod_l`; `hh_tandem_l` /
  `hh_tandem_r` and `hh_pusher` / `hh_pusharm` for drawn tandems and a lift axle; on a tractor, `tandem_fl`,
  `tandem_fr`, `tandem_rl`, `tandem_rr` drawn with the physics rear wheel's transform, so a 6x6 look turns and
  bounces with its 4 physics wheels.
- **Bring to me lands next to you, on foot or driving.** The game's own bring puts a machine beside the forward
  station whenever you are near it, or in the site's delivery area, and refuses while you sit in a machine. For
  spawner orders:
  - on foot, the station and the delivery area are skipped, so the game's own search picks the nearest flat, dry,
    clear spot around you;
  - seated, the game refuses every order, so the loader brings it itself: yours of the row out on the site is put
    down at the nearest free spot beside the machine you drive, else a new one is spawned there by its class (named
    as the row) and made yours;
  - yours already beside you (within 30 m, or you sit in it): another one, `<row>_<N>` (the first free N, 15
    letters at most), put down beside you and made yours. Any number, kept in the save;
  - "At the station" with yours already out: put down beside the site's forward station. The game's own order
    would move it there too, but bills a $100 recovery for it. A site with no forward station is said up front;
  - loose boxes are spawned by the loader and put down the same way, around you or your machine.

  The station board's own orders are unchanged.

## The spawner (F10)

`src/kit_spawner.cpp`. In a site, **F10** brings out a sheet of the game's paper (clip, ruled paper, the game's
Roboto and Courier Prime faces, red pen) headed "SPAWNER", with "IN A SITE" under the title (or "NOT IN A SITE -
LOAD ONE TO ORDER"). Three tabs, **Machines**, **Attachments**, **Trailers**; each lists the mods' rows under
"From mods", with the mod's name on a small inked tag (smaller, then cut short with "..", when a long row name
leaves little room), and the game's own folded under a bar. **Order: Bring to me / At the station / Send back /
Remove**, then the row's button. The mouse is the sheet's while it is out. The key is `spawner menu` in
`mod_configs\mod_loader.ini` (default F10; a key from the old `mods\modloader.ini [spawner] key` is taken over the
first time the file is written).

How: the game is built with Dear ImGui 1.92.9, docking branch. The loader compiles the same version
(`third_party/`, MIT) and draws with it in the game's own context (`GImGui`) and allocator, using the game's own
fonts (found by their file names in the game's font atlas). Before it does, it checks the game's code for the
context's size, its `NextWindowData` offset and the allocator slots; if any differ the spawner stays off and the
kit's F6 menu stays. Orders go through the kit menu's `order()` (`KitCallOrder` in `src/kit_thunks.asm`), so loose
boxes, mod trailers and "Bring to me" work the same way. The spawner is there also when no mod adds a machine (it
lists the game's own then). The HUD call it rides on is skipped while the game's debug overlay is off, so the call
after it brings the spawner, code mods' windows and the notes then.

## Events for code mods

The loader owns every change to the game's code; a mod DLL never patches the game itself. A mod names the moments it
wants to run in, `events = [...]` in its `mod.toml`, and the loader puts only those hooks in at start (an event no
installed mod names costs nothing; a few are in anyway because the loader uses them itself: `tick` and `draw_item`
when there are catalog rows or water tanks, `frame` with the spawner, `trailer_item` with water tanks). The DLL
binds with `MLBind()` (`sdk/modloader.h`: it calls the `ModLoaderApi` export of the game folder's `version.dll`)
and `Subscribe`s.

| event | where the loader calls it | used by |
|---|---|---|
| `tick` | the game's springs update, once per simulation step (main thread) | Heavy Haul, Diesel Smoke |
| `frame` | the HUD, inside the game's Dear ImGui frame | Diesel Smoke's sheet, Cab Screen |
| `draw_item` | the draw-item routine's entry, every draw item | Diesel Smoke (stack positions) |
| `trailer_item` | the trailer draw's call of the draw-item routine | Heavy Haul (ramps, tub, tailgate, straps) |
| `trailer_mask` | the trailer's soil mask (vtable slot 29), chained | Heavy Haul (end dump) |
| `physics_step` | just before each physics step (physics thread) | Heavy Haul (straps) |
| `machine_panel` | the machine panel, after its DIFF row | Heavy Haul (BED / GATE rows) |
| `cab_screen` | around the game's draw of the in-cab screen | Cab Screen |
| `camera` | before the game's camera update | Cab Screen |

Every callback is called inside `__try` / `__except`. A callback that faults is logged (the first three times) and
is no longer called after five faults. Up to 16 subscribers per event.

## Settings: mod_configs

`<game>\mod_configs\` is a folder next to `mods`, one `.ini` per mod, `name = value` lines with a `#` note above
each, written for people opening them in Notepad (`src/mod_config.cpp`).

- The loader's own file, `mod_loader.ini`, is built in: `spawner menu = F10`, `no machine limit = true`.
- Every other file is declared by the mod it is for: the `[[setting]]` rows of its `mod.toml` (`name`, `default`,
  `help`). The file is named after the mod's folder. `water_tanks.ini` is declared by the loader when a water tank
  is installed.
- At start the loader writes a file with its defaults when it is missing, and appends settings a newer version
  declares to an older file, leaving the player's lines alone. Nobody gets files for mods they do not have.
- Edits count within a second, no restart: a lookup checks the file's time at most once a second. A value that is
  not a key keeps the default and says so in the log, once.
- Delete a file to get its defaults back on the next start. Zips should **not** carry these files: an update would
  overwrite the player's keys.

Keys: a letter or digit, `F1`..`F24`, `PageUp`, `PageDown`, `Home`, `End`, `Insert`, `Delete`, arrows (`Up`...),
`Space`, `Tab`, `Enter`, `Backspace`, `CapsLock`, `Pause`, `ScrollLock`, `Numpad0`..`Numpad9`, `NumpadPlus`,
`NumpadMinus`, `NumpadStar`, `NumpadSlash`, `NumpadDot`, `Mouse3`..`Mouse5`, punctuation (`` ` `` `;` `/` `[` `]`
`\` `'` `,` `.` `-` `=`); `Ctrl+` / `Alt+` / `Shift+` in front; `A or B` for two keys; `none` for off. A hotkey
without Ctrl / Alt does not fire while they are held (so `Alt+I` is not `I`); Shift held does not stop a key that
does not ask for it. Keys only count while the game's window is in front.

## On screen

`src/kit_notice.cpp`. The main menu's foot line ("Dirt Town by ...") is one `ImDrawList::AddText` call; the
loader's `KitFooterText` draws it, then "Mod Loader active - v2.2.0 - N mods installed" left of it in the same face,
size and colour, and for 7 s after the menu first shows a slip at the top, "Mod Loader 2.2.0 loaded - N mods". N
counts the mod folders with a `mod.toml`, `override\`, `sites\` or a code `.dll`.

Other mods' notes go below the slip: `version.dll` exports `ModLoaderNoticeBottom()` (y in pixels; -1 while the menu
is not up yet, so leave one note's room; 0 when the top is free) and `ModLoaderVersion()`. The trainer uses them.

## One loader for every mod

From 2.0 the loader is its own download and no mod zip carries `version.dll`. The loader's own zip holds it twice:

```
version.dll                               next to dirttown.exe
mods\mod_loader\loader\version.dll        the same file
```

At start the loader reads the version mark (`DT-MOD-LOADER-VERSION=x.y.z;`) of every `mods\*\loader\version.dll`;
when one is newer than itself it renames itself to `version.dll.old` and copies the newer one in its place, for the
next start (which deletes the `.old`). So when an old 1.x mod zip puts an older `version.dll` next to the exe, 2.0
comes back by itself. `loader\` folders are never served as game files.

Releasing a changed loader: bump `LOADER_VERSION` in `src/loader.cpp` and the numbers in `src/version.rc`, build,
test in game, pack. Mods do not need repacking.

## Messages to the player

`mods::Notice`: a message box on its own thread, shown once per key; the keys shown are kept in
`mods\modloader_notices.txt` (delete it to see them again). Messages are shown for:

- mods that need a newer loader (or a restart, after the loader updated itself);
- zips that could not be used;
- content made for other loaders: `mod.dtenc` packs, folders with a `mod.json` and no `mod.toml` or `override\`,
  zips with no mod in them, `modloader_dt.exe` next to `dirttown.exe`;
- a game build the engine changes are not for (only when an installed mod has catalog rows or events).

## The log

`mods\modloader.log` is written fresh at every start. It lists:

- the loader version and the game folder;
- every mod folder found (and from which zip), and every mod skipped with the reason;
- each mod's override files and `mod.toml` contents: files, site edits, catalog rows, skipped rows and why;
- the engine changes made, and any that were left out and why;
- each code mod: `code mod loaded: ...` or `code mod FAILED to load (error N): ...`, and what each one logs;
- each override as it is served, and each data file the game reads, once (`read <path>`);
- the settings in force.

## Developer files: kit_cmd.txt and kit_boxnames.txt

For setting up test scenes and screenshots. Neither file is needed to play.

**`<game>\mods\kit_cmd.txt`** is read on the game thread about twice a second while you are in a site, then renamed
to `kit_cmd.done`. One command a line; the results go to `mods\modloader.log` (mostly as `cmd: ...` lines):

| command | what it does |
|---|---|
| `dump` | every machine: number, name, position |
| `put <name> <x> <z> <heading>` | the game's put-down (ground height, attachments follow); heading in degrees |
| `place <name> <x> <y> <z> <yaw>` | the game's place-at, exact height; yaw in degrees |
| `spawn <kind> <name> <x> <z>` | a machine of a stock kind named `<name>` (both 15 letters at most) |
| `ground <x> <z>` | the ground height there |
| `peek <name> <hex offset> [n]` | n bytes (up to 64) of the machine object |
| `owners` | the game's state and owner bytes, per machine |
| `why` | the game's "which is yours" checks, per machine |

A mod trailer is spawned by its stock class with the row's name, for example `spawn bale_trailer lowboy_1 10 20`:
a trailer named `lowboy_N` then gets the mod's spec. A trailer row's own name as the kind (`spawn lowboy ...`) goes
as its stock class too (`KitSpawnFix`, see Trailers of mods), but keeps the name you give it.

**`<game>\mods\kit_boxnames.txt`** (optional): `<box name> <token> [<n>]` a line, for example
`hooklift_2_tipper ht75`, gives the box a stock hook truck starts with the file of the loose box whose prefix starts
with that token; with `<n>`, only the n-th truck (1-based, in the order the game builds them) whose box has that
name.

## Source map

| file | what is in it |
|---|---|
| `src/loader.cpp` | the proxy, start-up, overrides, sites, code DLL loading, self-update |
| `src/mod_dirs.cpp` | mod folders, zips (with `src/inflate.h`), messages, the exe's SHA-256 |
| `src/kit.cpp` | `mod.toml` reading, site edits, catalog rows, the engine changes and the build check |
| `src/kit_dec2.h` | the kit's code and tables (not in the public repository) |
| `src/kit_thunks.asm` | the jumps from the game's code into the loader |
| `src/kit_bring.cpp` | deliveries (bring to me, at the station, another one, seated), ownership, `kit_cmd.txt` |
| `src/kit_board.cpp` | the forward station's board past 40 rows |
| `src/kit_models.cpp` | mods' trailers, moving parts, voices, dump-only hook trucks, the event hooks' targets |
| `src/kit_water.cpp` | water tanks |
| `src/kit_spawner.cpp` | the F10 spawner, cards and notes on screen |
| `src/kit_notice.cpp` | the main menu line and the start-up slip |
| `src/ml_api.cpp` | the code mods' API and the event dispatch |
| `src/mod_config.cpp` | `mod_configs\*.ini` and hotkeys |
| `src/version.def`, `src/version.rc` | the exports and the file's version info |
| `sdk/` | what mod makers need: `modloader.h`, `paper.h`, `imconfig_game.h` |
