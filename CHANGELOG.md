# Changelog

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
