# Changelog

## 2.4.0

- Mods made for another game build load anyway, on trial: if one stops the game it is turned off by itself the next start (for that build, until the mod updates). A code mod that faults 3 times is turned off for that game start. `strict game versions = true` keeps the old way. See GAME_VERSIONS.md.
- Luau: `loader.gauge` (bars on screen), `world.events` (machines added and removed, boarding, entering a site) and the `store` table (values kept between game starts, `mods\.data`). See LUAU.md.
- Modder mode (`modder mode = false` by default in mod_loader.ini): the tools for mod makers, the inspector (now Ctrl+F6, F6 is free for other mods) and hot reload, only work with it on. Players get only the mod loader. See MODDER_MODE.md.

- Hot reload for code mods: `hot reload = true` in `mod_configs\mod_loader.ini` loads each DLL from a copy and
  swaps in a rebuilt DLL while the game runs (optional `MLUnload` export). See HOT_RELOAD.md.
- Fix: a code mod's 17th callback for one event was dropped silently; the log now says so.
- Fix: Luau functions added by code mods are now read under a lock (a mod adding one while a machine's scripts
  started could crash).
- New tool `tools/dt_check.py`: checks a format 2 mod before you start the game, including the 2026-12-10 staging rows
  (wheels, axles, bogies, articulations, steers, roll springs, wheel drive, container, tailgate).
- OFFICIAL_MODS.md: what the 2026-12-10 staging kit adds.
- Staging 0.2.0 5c25db8fe242 (Steam build 27290801, 2026-12-10): the loader's hooks, F10 spawner, ml API and Luau
  libraries are ported from 48a77946f76f. The site's fields moved +0x20 (the machine's did not), and the main loop now
  keeps the site in r12, so the frame hook has new stubs for that register. Since 2026-12-10 public is the same
  build. Tested in game: F10 spawn and remove, F6 inspector, the Luau calls, hot reload.

## 2.3.1

- Staging 0.2.0 48a77946f76f (Steam build 27267753, 2026-12-09): the loader's hooks, the F10 spawner, the ml API
  and the Luau libraries work on it too (6567e33bb70c and d688fe6ae923 still work). The build moved the site's
  fields and the machine's (+0x200); `world.money` and `terrain.material` are found on it by new patterns.
- The game's own mods are format 2 on 48a77946f76f. The loader reads the format the game takes from the game and
  copies only the `official\` folders of that format; copies of another format it made before are taken out of the
  game's mods folder, and the player is told once which mods need an update. A mod may carry one `official\`
  folder per format. See OFFICIAL_MODS.md, What changed in 48a77946f76f.
- Luau: the loader's tables are in all three scripts of a format 2 item (step, render, cab). LUAU.md says which
  calls belong in which.
- `world.money` is also found on d688fe6ae923 now.
- Staging 0.2.0 (6567e33bb70c): mods can add excavator buckets with their own model and digging. A
  `[[excavator_bucket]]` row (id, display) and the mod's `machines/<id>.toml`; F10 lists them under From mods,
  Bring to me. See MOD_FORMAT.md, Excavator buckets.
- Multiplayer, made with the game's own network: the F10 spawner and `loader.spawn` on a guest go through the
  game's order and its spawn beside you (the shop's), which ask the host, so a machine appears on every game. A
  machine is moved or put down only by the game that simulates it, and a guest's game leaves who owns what to the
  host. New `loader.simulator(name)`, `loader.simulated_here(name)` and `MLApi.Simulator`.
- Multiplayer: `loader.session()` (online, host, player) and `loader.is_host()` for mod scripts, and
  `MLApi.Session` (API 5) for code mods, found on every staging build by pattern. On a guest's game the calls that
  change the world (`world.set_weather`, `add_money`, `remove`, `complete_job`, `terrain.dig`, `fill`, `flatten`)
  are not made, with one line in the log: only the host's game owns the site, so a
  change on one guest's game would leave the players' worlds apart. See LUAU.md, Multiplayer.

## 2.3.0 - 2026-12-08

- Luau for modders: every script of a mod in the game's own format now also gets a `loader` table: the loader and game
  versions, `loader.log`, `loader.toast`, `loader.player_pos()` and `loader.controlled()` (docs/LUAU.md).
- The `world` table in Luau: the site's clock, its weather (season, temperature, rain, snowfall, wetness), every
  machine with its position, a machine by name and the nearest machine to a point (docs/LUAU.md).
- The `terrain` table in Luau: the ground's height and material at any point (docs/LUAU.md).
- `world.info(name)`: another machine's running, rpm, speed, throttle, load and more, for machines made in the
  game's machine format.
- `terrain.dig`, `terrain.fill` and `terrain.flatten`: scripts change the ground through the game's own ground
  edits, so its look, physics and multiplayer follow.
- `loader.marker(id, x, y, z, text)`: labels pinned to points in the world, with the distance.
- `world.jobs()` and `world.complete_job(name)`: the site's job tasks with their area, material and progress,
  and a way to mark one done.
- `world.money()` / `world.add_money(amount)`: the balance, read and changed from a script.
- `world.move(name, x, z, yaw)` and `world.remove(name)`: scripts put any machine down anywhere or take it off
  the site, with the game's own put-down and removal.
- `loader.spawn(item)` orders shop items from a script, through the F10 spawner.
- `world.set_weather{...}`: season, temperature, rain, snowfall and wetness from a script, held until
  `world.set_weather(nil)`.
- `loader.key_held` / `loader.key_pressed`: a mod's own keys (its `[[setting]]` list) in Luau.
- `loader.show(id, text)`: lines of text on screen from a script.
- Code mods can add Luau functions every script gets: `MLApi.luau` (the game's Luau C API) and `LuauFunction`
  (SDK API version 4).
- The loader finds the game's Luau through Luau's own libraries, not fixed addresses, so this keeps working when the
  game updates (checked on d688fe6ae923 and 6567e33bb70c).
- A mod folder holding only official\<folder>\ (a vehicle in the game's own format, no mod.toml of the loader's
  beside it) is now handed to the game too. Before, only mods with their own mod.toml were.
- The inspector, F6: a tool window for mod makers with the site's machines and a live memory view (hex, floats,
  doubles, ints, pointers you can follow; changed bytes lit; dumps to mods\inspector; the site itself too). docs/INSPECTOR.md.
- docs/ROADMAP.md: the plan for opening up more of the game to mods. Not in this version: time of day (staging
  0.2.0 draws daylight whatever the hour), props and adding tasks to a job.

## 2.2.2 - 2026-12-08

- Game build 9b728dc85f75: mods can add 87 shop rows in all, not 24. The loader's shop tables (rows, aliases,
  the spawn list, their names) moved to a block of their own; the game walks 127 shop rows at most (it counts them
  in one signed byte), 40 of them its own. A row past 87 is skipped with "too many catalog entries (87 at most)".
- Game build 9b728dc85f75: ordering a mod's attachment whose class is another one (a row with class =
  "excavator_bucket" and its own name) no longer stops the game with "'<row>' is delivered alone and is no
  implement kind". The order goes to the game as the row's class, named <row>_<n>, the same way mods' trailers
  already did. The kind is also fixed when it comes in the game's order record (the shop), not only in the
  request. The attachment is the game's own one of that class: on this build an attachment row's kind does not
  give it a spec or mesh of its own.

## 2.2.1 - 2026-12-08

- Mods put in the game's own mods folder (AppData\Roaming\Dirt Town\<id>\mods, the folder the game's MODS button
  shows) are moved to the mods folder next to dirttown.exe at the next start, and load from there. The game
  refused them there ("mod.toml: format is missing") and the loader never looked, so no mod loaded. Only mods
  for this loader move: the game's own mods (format = ...) and the loader's own copies stay where they are. The
  loader says once which mods it moved, and which it left because the same mod is in both folders.

## 2.2.0 - 2026-12-08

- Works on the new staging build 6567e33bb70c (game 0.2.0): the F10 spawner (bring to me, at the station, send back,
  remove, another one), code mods' tick, frame, draw_item, cab_screen and camera, and the line on the main menu.
  The staging build before it (d688fe6ae923) keeps working too.
- When the game updates to a build this loader does not know yet, the message now says plainly that the game
  updated, which of your mods are off until a loader update, and that vehicle mods in the game's own format, map
  mods and file mods still work. It no longer tells you to switch Steam branches. It shows once per game build and
  the game keeps starting behind it.
- Docs for the game's 0.2.0 mod format: bigger limits (16 MB models, 1024 parts, 33 bodies, 32 joints, 4 outlets),
  the `[camera]` table, the Python 3.11 packer, saves and multiplayer on 0.2.0 (docs/OFFICIAL_MODS.md,
  docs/GAME_VERSIONS.md). New: props (posts, signs, walls) in docs/MAKING_MODS.md, a release checklist, and
  tools/dt_glb.py, which turns a .mesh into a GLB for the game's own packer.

## 2.1.4 - 2026-12-08

- A mod unzipped one folder too deep (mods\dump_truck\dump_truck\mod.toml, or mods\SomeName\mods\dump_truck\...)
  showed 0 mods. The loader now finds the mod inside and loads it from there (modloader.log says where).
- When the game's own mods folder (%APPDATA%\Dirt Town\<Steam id>\mods) is not there yet, the loader makes it, so
  vehicle mods show in the game's MODS page on the first start too.
- The main menu line counted 0 mods when your mods were vehicle mods the game loads itself. They count now.
- version.dll now carries its publisher and license in its file details. Windows Defender flagged 2.1.3 as
  Program:Win32/Contebrew.A!ml (a machine-learning guess); 2.1.4 scans clean. TROUBLESHOOTING says what to do if yours is flagged.

## 2.1.3 - 2026-12-08

- Staging: Bring to me from the seat of a machine works for trailers too. The game only brings them to you on foot,
  so the spawner puts a new one down beside your machine itself (and makes it yours).
- When the game still sends nothing because you sit in a machine, the spawner says to get out first instead of
  "its note at the top says why".
- Remove on a machine the site started with: the game puts it straight back as a new machine, so the spawner now
  sees that and says it stays (it is no longer yours) instead of saying it was removed.
- When the game crashes, mods\modloader.log now ends with a CRASH line: the error and the file it happened in
  (a mod's DLL, the loader or the game), so a "game will not start" report says where to look.
- Spawner self-test for testers and mod makers: put a file named spawner_test.txt in the mods folder while a site
  is open and the spawner brings and removes every machine on the board one by one, then writes
  mods\spawner_test_result.txt with PASS or FAIL for each (write "attachments" in the file to test those too).
- Staging: rows the game itself never spawns (tracked carrier, tipping trailer, wheel loader bucket, angle plow,
  pallet forks, jib) now say so instead of "the game did not send it". When the game hands over the site's own
  machine instead of a new one (the crusher and screener), the note says that too.

## 2.1.2 - 2026-12-08

- Staging d688fe6ae923: the F10 spawner sheet now gets the mouse while it is out (the camera stops turning and its
  tabs, order modes and Spawn buttons take clicks), as on public.
- Staging: Bring to me on foot puts a new machine or trailer down next to you once the station has it (it stayed
  beside the forward station before).
- Remove on a machine the site started with: the game keeps those on the site, so the spawner now says so (it is no
  longer yours) instead of saying it was removed.
- The note at the bottom of the spawner wraps whole words only.

## 2.1.1 - 2026-12-08

- The F10 spawner is back on staging d688fe6ae923. It lists the forward station's own catalog there: the game's
  machines, attachments and trailers, then its mods' items. Bring to me, At the station, Send back, Remove and
  another one (Bring to me again when yours is beside you) work as on public; Remove works for every row there.
  Orders go through the game's own station order, so a mod's machine comes as the station brings it.
- mods\kit_cmd.txt (the test command file) works on staging too (not its antitip verbs).
- On 9b728dc85f75 (public) nothing changes.

## 2.1.0 - 2026-12-07

- Works on the new staging build 0.1.0 d688fe6ae923, the first with the game's own mods (the MODS button). There the
  loader does files, maps and code mods, and gives code mods the events tick, frame, draw_item, cab_screen and
  camera, plus the loader's line on the main menu. Machines come from the game's own mods.
- A mod zip may carry its machines in the game's own format too, in `mods/<mod>/official/<folder>/`. On a game with
  its own mods the loader copies that folder into the game's mods folder
  (`%APPDATA%\Dirt Town\<account>\mods`), keeps it up to date with the zip, takes it away when the zip goes, and
  leaves the loader version of that mod out. Folders the loader did not make are never touched.
- On a game with its own mods, `[[catalog]]` rows are not used (no store rows, no ship.toml edits), so the game's
  data stays its own.
- On 9b728dc85f75 (public) nothing changes.
- New docs/OFFICIAL_MODS.md: the game's format next to ours, and how to move a machine mod over. New tool
  tools/dt_glb.py: a .mesh to a GLB for the game's packer. Material slot 5 is called glass now, as the game does.
- `ml->Controlled`, `ml->PlayerPos` and the walker read the site at the right offsets for each game build (they
  moved on d688fe6ae923), so code mods see the machine you sit in there too. On a build the loader does not know
  they return 0 rather than guess.
- A machine bought at the game's forward station is called `delivered_<name>` in the site. Code mods that match
  machines by name should skip that prefix (Diesel Smoke does).

## 2.0.5 - 2026-12-07

- Machines and trailers with a full load no longer tip over on small bumps. The game's loose load is its own
  simulation and leans on the bed with its full weight while the bed body itself is light, so a full dump bed could
  push its frame over on a small bump of dirt. New `[[catalog]]` key `anti_tip = true`: the bed body carries the
  load's mass (the weight on the ground stays the same), and the machine with its bed, tailgate and a mounted box is
  held together against rolling over, more with a heavier load. It only helps back toward the ground's lean and
  fades out past 30 degrees, so driving off an edge still tips. `anti_tip_strength` (1 to 3) sets how much.
- Mods built for 2.0.0 to 2.0.4 work unchanged.

## 2.0.4 - 2026-12-07

- Works on both Steam branches. Public and staging are the same game build (0.1.0 9b728dc85f75) since 2026-12-07,
  and the loader now goes by the game's build id, not the branch: no more "switch to staging" message.
- The loader reads the game's own build id from `dirttown.exe` and the Steam branch from Steam's app manifest, and
  writes both on line 2 of `mods\modloader.log`.
- New `mod.toml` line `game = ["9b728dc85f75"]`: the game builds a mod is made for. On any other build the mod is not
  loaded and the player is told once. Only for mods with their own addresses; mods that use the loader's features
  leave it out and follow the loader. See docs/GAME_VERSIONS.md.
- SDK API version 3: `ml->game_id`, `ml->game_version`, `ml->steam_branch` and `ml->engine`, so a code mod can pick
  its addresses by game build and see whether events are in.
- On a game build the loader does not know, the message names the build you have and the one the loader is made
  for, and says what to do.
- Mods built for 2.0.0 to 2.0.3 work unchanged.

## 2.0.3 - 2026-12-07

- New for code mods: `HookCall` (SDK API version 2). A mod can ask the loader to hook one call or jmp of the game
  with its own addresses, on any game build, the public branch included. The loader checks the bytes first (wrong
  build: nothing changed, 0 back and a log line), chains two mods on the same call and refuses calls it changed
  itself. See docs/CODE_MODS.md.
- `MLBind()` in the SDK falls back to the version 1 table on an older loader; check `ml->version` before using what
  version 2 added.
- Mods built for 2.0.0 to 2.0.2 work unchanged.

## 2.0.2 - 2026-12-07

- Fix: the game stopped with "'lowboy' is delivered alone and is no implement kind" when a mod's trailer was ordered
  by the game itself, for example brought out from the forward station's board after it was sent back. The loader now
  turns any spawn of a mod trailer's row into its stock class, named so it keeps the mod's spec. The F10 spawner was
  not affected.

## 2.0.1 - 2026-12-07

- Tailgate lock key for hook trucks: Y (`tailgate lock` in `mod_configs\mod_loader.ini`) locks or lets go the
  tailgate of the dump body a hook truck carries, the game's own hook truck and every mod built on it. The game has
  this action (machines.tailgate_lock) but ships it with no key; the loader calls the game's own routine. If the
  game's action is bound to the same key the tailgate still flips once.

## 2.0.0 - 2026-12-07

**One loader for every mod.**

- The loader is its own download, installed once. Mod zips no longer carry `version.dll`; every mod runs on the one
  loader.
- The loader's zip keeps a spare copy in `mods\mod_loader\loader\version.dll`. If an older mod zip puts an older
  `version.dll` next to the game, the newer loader puts itself back at the next start.

**Code mods: an event hub instead of patches.**

- New SDK, `sdk/modloader.h`: a mod DLL binds with `MLBind()` and subscribes to events: `tick`, `frame`,
  `draw_item`, `trailer_item`, `trailer_mask`, `physics_step`, `machine_panel`, `cab_screen`, `camera`.
- A mod names its events in `mod.toml` (`events = [...]`); the loader puts a hook into the game only for events some
  installed mod asks for.
- The API table (`MLApi`): settings and hotkeys (`Setting`, `SetSetting`, `KeyHeld`, `KeyPressed`, `KeyName`), paper
  cards and notes on screen (`Card`, `Toast`), the mouse for a mod's window (`FreeMouse`), the game's Dear ImGui and
  fonts (`ImGui`), `NoticeBottom`, `Controlled`, `PlayerPos`, `MachineName`, `Log`.
- `sdk/paper.h`: the spawner's paper look for mods' own windows.
- Every callback is guarded; one that keeps faulting is switched off and logged.
- Diesel smoke, the lowboy ramps, the end dump, load straps and the cab screen are no
  longer built into the loader: each is now its own mod's DLL on these events.

**Settings from mod.toml.**

- A mod declares its settings with `[[setting]]` rows (`name`, `default`, `help`). The loader writes
  `<game>\mod_configs\<mod folder>.ini` with them, appends settings a newer version adds without touching the
  player's lines, and reads edits live (within a second).
- Only the loader's own `mod_loader.ini` is built in; nobody gets settings files for mods they do not have.

**Data-driven catalog rows.**

- What used to be built in for one mod is now a flag any mod can set on a `[[catalog]]` row: `voice` (with
  `voice_turbo`, `voice_gain`, `voice_spool`), `dump_only`, `lift_axle_up`, `water_tank`.
- A row whose class differs from its name makes that class spawnable on every map (the tractor class, for example:
  the Long-hood tractor can be brought as "another one", and the game's own farm tractor can be spawned).

**Spawner (F10).**

- **At the station** with yours already out on the site: it is put down at the forward station, free (the game's
  own order bills a $100 recovery for that). A site without a forward station is said up front.
- **Bring to me** with yours already beside you: **another one** (`<row>_<N>`), as many as you like, each yours and
  kept in the save.
- **Bring to me while seated** in a machine: the loader brings it and puts it down beside the machine you drive
  (the game refuses orders from the seat).
- **No machine limit** (`no machine limit = true` in `mod_configs\mod_loader.ini`, the default): a site takes any
  number of machines. Set it to `false` for the game's limit.

## 1.x - 2026

The loader shipped inside each mod's zip. Over the 1.x versions it gained data overrides by game path, custom sites
installed into player profiles, support for Spawn Menu kit mods and catalog rows, zipped mods (1.9), the
F10 spawner in the game's paper look, settings files in `mod_configs` (1.8.3), the self-update between copies (1.6),
and the on-screen loader notes.

