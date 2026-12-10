# Roadmap: opening up Dirt Town for modders

The goal: whatever a modder imagines, the engine should limit it as little as possible. Each part of the game is
opened in a simple, documented way, first for Luau scripts (no compiler needed), and through the same C API for
code mods.

Rules for every step:

- **Builds change often.** New features find the game's code through patterns and the game's own data (strings,
  tables, Luau's libraries), not fixed addresses, and are checked on at least two game builds.
- **Read first, then write.** Each system gets read access first, then changes once the read side is proven.
- **Multiplayer stays safe.** Anything that would make two games disagree is marked as local, or off in sessions,
  until there is a way to sync it.
- **Every feature has a docs page, an example and its log lines**, like [LUAU.md](LUAU.md).

## Stage 1: the base (loader 2.3)

- [x] The game's Luau found on any build (`src/luau_bridge.cpp`), checked on d688fe6ae923 and 6567e33bb70c.
- [x] The `loader` table in every mod script: version, game id, log, toast, player position, driven machine.
- [x] `MLApi.luau` + `LuauFunction` (API v4): code mods add Luau functions.
- [x] Tested in game (6567e33bb70c, 2026-12-08).
- [x] An in-game inspector (key set in mod_loader.ini, [INSPECTOR.md](INSPECTOR.md)) (a loader window): browse the site, machines and their values live. It is also the tool
      used to work out each system below.
- [ ] Move the loader's older hooks (events, spawner) to found-by-pattern addresses, so a game update breaks less.

## Stage 2: reading the world

- [x] `world`: tick, weather (season, temperature, rain, snowfall, wetness), machines, find, nearest (2.3.0).
- [x] Time of day: looked into (2026-12-08). The game has none in the simulation: the sun stands at `look.toml`'s
      `[sun] hour` (8.0) and `day_minutes = 0` turns its cycle off; `[night] cycle_minutes` is the look's own night
      setting. The loaded `[sun]` block sits in an object on the main thread's stack (+0x148: hour, azimuth,
      latitude, day_minutes), with no stable path from the site yet. Scripts that want a clock use `world.tick()`.
- [x] `world.info(name)`: other machines' readings, for machines in the game's machine format (2.3.0).
- [ ] Readings of the game's built-in machines (dozer, hooklift, walkers): a different class, its own offsets.
- [ ] Machines' kind and owner in `world.machines()`.
- [ ] Any machine as a read-only handle: position, speed, engine, joints, the same readings `machine` gives for your
      own.
- [x] `terrain`: ground height and material at a point (2.3.0).
- [ ] `terrain`: dirt and snow depth at a point.
- [ ] `player`: position, on foot or seated, camera.
- [x] `economy`: money, jobs and their progress (`world.money`, `world.jobs`, 2.3.0).

## Stage 3: changing the world

- [x] `loader.spawn(item)`: shop items through the spawner (2.3.0).
- [x] `world.move`: machines put down anywhere with the game's own put-down (2.3.0).
- [x] `world.remove`: the game's own machine removal (2.3.0).
- [ ] Props: on hold. Play stands a site's props only when the site is built; adding one live means the editor's
  rebuild or the game's draw lists, both deep. Later.
- [x] `loader.is_host()` and `loader.session()`, so scripts know whose game changes the world; the world-changing
  calls do nothing on a guest's game; `MLApi.Session` for code mods (2.3.1).
- [ ] Messages between the players' scripts (a mod's own data sent to the host and back). Needs the game's network
  layer; later.
- [x] `loader.marker`: labels pinned to world points, from the game's own camera (2.3.0).
- [x] `terrain.dig` / `fill` / `flatten` through the game's own ground edits (2.3.0).
- [ ] A straight ridge was left across a dug pit along old tread marks: check the game's rut layer.
- [ ] Paint the ground, snow and water; a material by name for `fill`.
- [x] `world.set_weather` (2.3.0): the same values the game's season choice sets. Staging 0.2.0 shows no falling
      snow or rain for any weather (its own winter included, tested on a new site): nothing more to drive yet.
- [x] `world.money` / `world.add_money` (2.3.0; found from the game's sale, 6567 and later).
- [x] `world.jobs()`: the site's job tasks, their areas and progress (2.3.0, read-only).
- [ ] Time of day: on hold. Staging 0.2.0 draws daylight whatever the hour (the site's `hour = 2` still shows day), so there is nothing to drive yet.
- [x] `world.complete_job(name)` (2.3.0).
- [ ] Adding tasks to a site's job.
- [x] `loader.show`: text lines on screen (2.3.0).
- [x] Markers in the world (`loader.marker`, 2.3.0) and gauges (`loader.gauge`, 2.4.0).
- [x] Mod save data (`store`, 2.4.0) and site events (`world.events`, 2.4.0).
- [ ] Windows, camera control (zoom limits).
- [ ] Driving a machine nobody sits in from a script.
- [x] `loader.key_held` / `loader.key_pressed`: a mod's own keys, through `mod_configs` (2.3.0).

## Machines for mods

- [ ] Excavator attachments: the game's own format only has the drawbar and the wheel loader's bracket as mounts.
      Look into a coupler mount for excavator buckets (asked for on Discord).

## Stage 4: scripts without a machine

- [ ] Site scripts: a mod's `.luau` that runs every tick with no machine (game modes, jobs, events, tools).
- [ ] A live script console for testing.

## Stage 5: deeper engine access

- [ ] Physics (Jolt) bodies and constraints beyond a machine's own.
- [ ] Audio: play the game's sounds and a mod's own anywhere.
- [ ] Rendering hooks: materials, lights, decals.
- [ ] Saves: a mod's own data saved with the site.
