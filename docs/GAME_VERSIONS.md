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

The loader 2.0.4 is made for game build **0.1.0 9b728dc85f75**. Since 2026-12-07 that build is on **both** Steam
branches, public and staging, so every mod works on either one. Nobody has to switch branch.

## Branches are not versions

Steam has two branches of Dirt Town: `public` (what everyone gets) and `staging` (the beta, "the next build,
before everyone gets it"). A branch is only a pointer to a build. When the developers try a new build they put it on
staging; when it is ready, public gets the same build. So:

- sometimes both branches are the same build (like now), and sometimes staging is ahead;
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
3. **Each mod's `game = [...]` line**, if it has one (see below). A mod made for other builds is not loaded, and the
   player gets one message that names it.
4. **The loader's own engine changes** go in only when the build id and the exe's size are the build the loader is
   made for. On any other build they stay out, and if a mod needs them the player gets one message naming those
   mods and what to do.

## What works on which build

| | the loader's build (0.1.0 9b728dc85f75, public and staging today) | any other build |
|---|---|---|
| file overrides, `[[site_edit]]`, sites (maps) | yes | yes |
| code mod DLLs are loaded | yes | yes (unless their `game` line leaves this build out) |
| `HookCall` (a code mod hooks a call with its own addresses) | yes | yes |
| code-mod events | yes | no |
| machines, attachments, trailers from mods; the F10 spawner; the store rows; no machine limit | yes | no |
| the loader's line on the main menu | yes | no |

The file reader the overrides use is found by its bytes, so file mods and maps usually survive game updates. The
machine features are tied to one build and come back with a loader update.

## For mod makers: which builds your mod is for

Most mods need to say **nothing**:

| your mod | write in `mod.toml` | it works on |
|---|---|---|
| files, a map, textures, data tweaks | nothing | every build |
| machines, attachments, trailers (`[[catalog]]`) | nothing | every build the loader supports: it follows the loader |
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
- On a build that is not listed the whole mod is skipped (its files and its DLL), the log says why, and the player
  gets one message: the mod, the builds it is made for, and the build they have.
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
| `ml->game_id` | the game's build id, `"9b728dc85f75"` (`""` if not found) |
| `ml->game_version` | `"0.1.0"` |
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

What players see: file mods and maps keep working. If a mod needs the machine features, a message names it and
says a loader update will follow; until then, if one of the branches still has the old build, they can switch to it
(Properties > Betas).

What mod makers do:

- data mods, machine mods and event-only code mods: nothing, they follow the loader;
- mods with their own addresses: find the new addresses, add the new build id to `game = [...]` (and to the DLL's
  table), release an update. Players on the old build keep working as long as the old id stays in the list.
