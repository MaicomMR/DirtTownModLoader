# Game versions and Steam branches

Which Dirt Town the loader and your mods work on, how the loader finds out, and how a mod says what it needs.

- [The short answer](#the-short-answer)
- [Branches are not versions](#branches-are-not-versions)
- [What the loader checks at start](#what-the-loader-checks-at-start)
- [What works on which build](#what-works-on-which-build)
- [For mod makers: which builds your mod is for](#for-mod-makers-which-builds-your-mod-is-for)
- [Code mods: reading the game version](#code-mods-reading-the-game-version)
- [When the game updates](#when-the-game-updates)

## The short answer

Loader 2.4.0 knows five game builds:

| build | Steam branch (2026-12-09) | what the loader does there |
|---|---|---|
| **0.1.0 9b728dc85f75** | public until 2026-12-10 | everything: files, maps, code mods and their events, machines from mods (`[[catalog]]`), the F10 spawner |
| **0.2.0 5c25db8fe242** | public and staging | the same as 48a77946f76f below (since 2.4.0; Steam build 27290801, 2026-12-10). Mod format 2 with wheels, axles, bogies, articulated steering and beds added (see [OFFICIAL_MODS.md](OFFICIAL_MODS.md#what-changed-on-staging-2026-12-10-wheels-and-articulated-steering)) |
| **0.2.0 48a77946f76f** | staging until 2026-12-10 | the same as 6567e33bb70c below (since 2.3.1; Steam build 27267753, 2026-12-09). The game's own mods are now **format 2** (see [OFFICIAL_MODS.md](OFFICIAL_MODS.md#what-changed-in-48a77946f76f-mod-format-2)): the loader copies only `official` folders written in format 2 |
| **0.2.0 6567e33bb70c** | staging until 2026-12-09 | the same as d688fe6ae923 below (since 2.2.0; this build keeps the site in another register, so the loader has its own hooks for it) |
| **0.1.0 d688fe6ae923** | staging until 2026-12-08 | files, maps, code mods and their events (tick, frame, draw_item, cab_screen, camera), the F10 spawner (since 2.1.1: the forward station's own catalog and order; Steam build 27212622; replaced on staging by 0.2.0, Steam build 27236198). Machines come from the game's **own** mods (format 1, see [OFFICIAL_MODS.md](OFFICIAL_MODS.md)): a mod zip with an `official` folder is put in the game's mods folder for you |

d688fe6ae923 is the first build with the game's own mod support (the MODS button on the main menu). From that build on,
machines, trailers and attachments are made in the game's format and the loader is for everything else.

What 0.2.0 changes for players and map makers (from the developers' notes):

- **Saves:** a site saved on 0.2.0 cannot be opened by the public build or by d688fe6ae923. A map mod made on 0.1.0
  still loads on 0.2.0, but a map you save in the 0.2.0 editor only works on 0.2.0 and later. Make public maps on the
  oldest build you want them to work on.
- **Multiplayer:** players on 0.2.0 can only join sessions with others on 0.2.0.
- The game's own mod format got bigger limits and a `[camera]` table: [OFFICIAL_MODS.md](OFFICIAL_MODS.md#what-changed-in-020).

## Branches are not versions

Steam has two branches of Dirt Town: `public` (what everyone gets) and `staging` (the beta, "the next build,
before everyone gets it"). A branch is only a pointer to a build. When the developers try a new build they put it on
staging; when it is ready, public gets the same build. So:

- sometimes both branches are the same build, and sometimes staging is ahead (like now);
- what a mod depends on is the **build**, not the branch name.

That is why the loader and `mod.toml` talk about game builds, and the branch is only shown to help the player.

The build id is the 12 hex digits after the game's version. Where to see it:

- line 2 of `mods\modloader.log`:
  `game: Dirt Town 0.1.0 9b728dc85f75, Steam branch public, Steam build 27184849`
- the game's own log, `%APPDATA%\Dirt Town\dirttown.log`: `Dirt Town 0.1.0 (9b728dc85f75)`

The same build id always means the same `dirttown.exe`, whichever branch it came from. The Steam build number
(27184849) can change without a new exe when only data changes, so the loader does not go by it.

## What the loader checks at start

1. **The game's build id**, read from `dirttown.exe` in memory (the game keeps its version and build id among its
   own texts).
2. **The Steam branch and build number**, from `steamapps\appmanifest_5275590.acf` (the branch you picked under
   Properties > Betas). Only for the log and the messages.
3. **Each mod's `game = [...]` line**, if it has one (see below). Since 2.4.0 a mod made for other builds still
   loads, on trial (see [Mods made for another build](#mods-made-for-another-build-on-trial)).
4. **The loader's own engine changes** go in only when the build id and the exe's size are the build the loader is
   made for. On any other build they stay out, and if a mod needs them the player gets one message naming those
   mods and what to do.

## What works on which build

| | 9b728dc85f75 (public) | d688fe6ae923 and 6567e33bb70c (staging) | any other build |
|---|---|---|---|
| file overrides, `[[site_edit]]`, sites (maps) | yes | yes | yes |
| code mod DLLs are loaded | yes | yes | yes (unless their `game` line leaves this build out) |
| `HookCall` (a code mod hooks a call with its own addresses) | yes | yes | yes |
| events tick, frame, draw_item, cab_screen, camera | yes | yes | no |
| `ml->Controlled`, `ml->PlayerPos` (the machine you sit in, where you are) | yes | yes | no: they return 0 |
| events trailer_item, trailer_mask, physics_step, machine_panel | yes | no | no |
| machines, attachments, trailers from `[[catalog]]`; the store rows; no machine limit | yes | no: the game's own mods do machines | no |
| the F10 spawner | yes (store catalog) | yes (the forward station's catalog: the game's machines and its mods' items) | no |
| the CRASH line in `modloader.log` | yes | yes | yes |
| a mod's `official\<folder>\` copied to the game's mods folder | - | yes | yes, on any build with the game's own mods |
| the loader's line on the main menu | yes | yes | no |

The file reader the overrides use is found by its bytes, so file mods and maps usually survive game updates. The
machine features are tied to one build and come back with a loader update.

## For mod makers: which builds your mod is for

Most mods need to say **nothing**:

| your mod | write in `mod.toml` | it works on |
|---|---|---|
| files, a map, textures, data tweaks | nothing | every build |
| machines, attachments, trailers (`[[catalog]]`) | nothing | 9b728dc85f75 only. On d688fe6ae923 and 0.2.0 6567e33bb70c ship them in the game's own format in `official\` ([OFFICIAL_MODS.md](OFFICIAL_MODS.md)) |
| a code mod that only uses events and the API | nothing | every build the loader supports: it follows the loader |
| a code mod with addresses of its own (`HookCall`, reading game memory at fixed offsets) | `game = ["9b728dc85f75"]` | only the builds listed |

So a mod made with the loader's own features never needs a repack when the game updates: the loader update is
enough. Only a mod that brings its own addresses names the builds those addresses are for:

```toml
name = "My camera mod"
version = "1.0"
loader = "2.0.4"
game = ["9b728dc85f75"]          # the builds this mod's addresses are for; add more as you port it
```

- Put `game` before the first `[table]` in `mod.toml`, on one line.
- Each entry is a build id, the full 12 digits or at least the first 7 (`"9b728dc"`). `"any"` means every build.
- On a build that is not listed the mod loads on trial (below). With `strict game versions = true` in
  `mod_configs\mod_loader.ini` it is skipped instead, as before 2.4.0.
- If the loader could not read the game's build id it loads the mod anyway (and the log says so).
- `game` needs loader 2.0.4. Write `loader = "2.0.4"` too, so an older loader (which ignores `game`) tells the
  player to update instead of loading the mod on the wrong build.

Do not write branch names in `mod.toml`. "staging" means a different build every few weeks.

For the player-facing text (README, Nexus page), say which game build the mod was tested on and that it needs the
Dirt Town Mod Loader. Do not tell players to switch branch unless their branch really has another build.

## Code mods: reading the game version

API version 3 (loader 2.0.4) tells a DLL which game it runs in (`sdk/modloader.h`):

| field | what it is |
|---|---|
| `ml->game_id` | the game's build id, `"9b728dc85f75"`, `"6567e33bb70c"` ... (`""` if not found) |
| `ml->game_version` | `"0.1.0"`, `"0.2.0"` ... |
| `ml->steam_branch` | `"public"`, `"staging"`, ... (`""` when the game is not from Steam) |
| `ml->engine` | 1 when the loader's engine changes are in, so events fire; 0 on another build |

Check `ml->version >= 3` before reading them. A mod that supports several builds keeps one address table per build
and picks it by `game_id`:

```c
typedef struct { const char* id; uint32_t site, target; } Build;
static const Build kBuilds[] = { { "9b728dc85f75", 0x7CA696, 0x7D1230 } };

const Build* b = 0;
if (ml->version >= 3)
    for (int i = 0; i < sizeof kBuilds / sizeof *kBuilds; i++)
        if (!strcmp(ml->game_id, kBuilds[i].id)) b = &kBuilds[i];
if (!b) { ml->Log(MOD, "made for other builds of the game: off"); return; }
ml->HookCall(MOD, b->site, b->target, (void*)&MyHook, (void**)&orig);
```

(The numbers above only show the layout; they are not real addresses.)

A mod with only events does not need any of this: on another build `Subscribe` answers 0 and nothing runs.

## When the game updates

What players see: file mods, maps and vehicle mods in the game's own format keep working (the game loads those
itself). If a mod needs the machine features, a message names it and says a loader update will follow; until then,
if one of the branches still has the old build, they can switch branch (Properties > Betas). The loader's message no
longer suggests this.

What mod makers do:

- data mods, machine mods and event-only code mods: nothing, they follow the loader;
- mods with their own addresses: find the new addresses, add the new build id to `game = [...]` (and to the DLL's
  table), release an update. Players on the old build keep working as long as the old id stays in the list.

## Mods made for another build: on trial

Most mods still work after a game update, so the loader (2.4.0 and newer) does not keep them out. A mod whose
`game = [...]` does not name the running build is loaded anyway, **on trial**:

1. The log says `loaded on trial` and the player gets one message naming those mods.
2. While the game runs, their names are kept in `mods\.data\loader_trial.txt`.
3. If the game exits cleanly or runs 10 minutes, they pass and nothing more happens.
4. If the game stops before that (a crash), the next start turns those mods off **for this game build**
   (`mods\.data\loader_turned_off.txt`) and tells the player once.
5. A new version of the mod (its `mod.toml` changes) gets a new trial; so does every mod after the next game update.
   To try the same version again, delete `loader_turned_off.txt`.

A code mod whose callbacks fault 3 times is turned off for the rest of that game start (all of its callbacks), with
a note on screen, whatever build it is made for. The game keeps running.

A crash on trial can come from something else than the mod; the player can then delete `loader_turned_off.txt`.
Players who want the old behaviour set `strict game versions = true` in `mod_configs\mod_loader.ini`.

For mod makers: keep `game = [...]` to say which builds you tested. Don't make your DLL refuse to run on other builds:
check that what you need is there (a pattern, a size, `MLApi` returning non-zero) and turn off only the part that is
missing, so the mod keeps working across updates and only needs a fix when something really changed.
