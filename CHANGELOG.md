# Changelog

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
