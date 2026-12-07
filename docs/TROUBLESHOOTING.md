# Troubleshooting a mod

Almost every problem shows up in **`Dirt Town\mods\modloader.log`**. The loader writes it fresh every time the game
starts. Open it with Notepad after the game has run (keep the game open, or start it again: the log is rewritten).

## First checks

1. The first line names the loader's version. No log at all: `version.dll` is not next to `dirttown.exe`, or the
   game was started from somewhere else.
2. Search the log for your mod's folder name. `mod folder ...\mods\my_truck` means the loader found it.
3. Then look for `kit mod <your mod's name>`: the line with your counts of files and rows.
4. Then search for `skipped`, `CONFLICT`, `not`, `FAILED`.

A message box in the game shows each problem **once**. To see the messages again, delete
`mods\modloader_notices.txt`.

## The mod is not found

| log line | what it means and what to do |
|---|---|
| *(nothing about your mod)* | the folder is not directly in `mods` (`mods\MyMod\my_mod\mod.toml` is one level too deep), or its name starts with `_` or `.` (parked) |
| `mods: X.zip holds no mod this loader reads (no mod.toml, override\, sites\ or .dll in it)` | the zip has your files but no `mod.toml` next to them. Add a `mod.toml` with a `name` line |
| `mods: X.zip not used: ...` | a broken zip, a password, or a packing method other than stored / Deflate. Zip it again with Windows or 7-Zip (zip, Deflate) |
| `mods: X.zip: ... skipped (a path that leaves its folder)` | a path with `..` in the zip |
| `mods: X.zip: my_mod is also a folder in mods (or another zip): that one is used, not the zip's` | you have the folder and the zip: the folder wins. Remove one |
| `mod X: enabled = false, not loaded` | `enabled = false` in its `mod.toml` |
| `mod X: needs loader 2.1 or newer (this is 2.0.1), not loaded` | the mod asks for a newer loader with `loader = "..."` |
| `mod X: a locked .dtenc pack for another loader, not loaded` | made for a loader that encrypts its mods. See [COMPATIBILITY.md](COMPATIBILITY.md) |

## The mod is found, but files or rows are not used

| log line | what it means and what to do |
|---|---|
| `kit mod X: mod.toml not read: ... line N` | a TOML mistake on that line: a missing quote or bracket, or a top-level key written after a `[[catalog]]` block. Top-level keys go first |
| `kit mod X: skipped, missing machines/....mesh (see its README)` | a file in `needs = [...]` is not in the mod. Check the path and spelling |
| `kit mod X: CONFLICT, machines/foo.toml also comes from Y (X wins)` | two mods give the same file. The folder name that sorts last wins. Use names of your own for new files |
| `kit mod X: catalog Y skipped: it needs a name and a display` | add `display = "..."` |
| `kit mod X: catalog Y skipped: its name is used twice` | another row (in your mod or another) has the same `name` |
| `kit mod X: catalog Y skipped: type must be machine, attachment or towed` | a typo in `type` |
| `kit mod X: catalog Y skipped: machines/<class>_<kind>.toml is not in the mod` | `class = "hooklift"` with `kind = "mytruck"` needs exactly `machines/hooklift_mytruck.toml` in your mod |
| `kit mod X: catalog Y skipped: trailer = "<file>" needs type = "towed" and machines/<file> in the mod` | a trailer row needs both |
| `kit mod X: catalog Y skipped: machines/lowboy.toml has no name = "..." or no [frame] eye` | the trailer's file must start with `name = "<class>"` and have a `[frame]` with `eye = [x, y, z]` |
| `kit mod X: catalog Y skipped: too many catalog entries (24 at most)` | all installed mods together have more than 24 rows |
| `kit mod X: trailer Y: the F6 menu spawns trailers whose row name has at most 8 characters` | shorten the trailer's row name |
| `kit mod X: loose box Y: too many loose boxes` | more than 16 loose boxes from all mods |
| `kit: X, edit on F: the text to find occurs 0 times (needs exactly 1), edit skipped` | a `[[site_edit]] find` text is not in the file exactly once. Copy it from the game's file (`dt_files.py get F`), including spaces |
| `kit: X edits F, which is not in the game: skipped` | the `file` of a `[[site_edit]]` is not a game file |

When all is well you see your counts, and when the game reads your files:

```
kit mod My truck 1.0: 3 file(s), 0 site edit(s), 1 catalog entry, 0 exe patch(es)
read machines/hooklift_mytruck.toml
override machines/hooklift_mytruck.toml -> ...\mods\my_truck\machines\hooklift_mytruck.toml (ok)
```

`override ... (FAILED, the game's copy is used)` means the file could not be read from your mod (locked, or deleted
while the game ran).

## Machines

| what you see | why |
|---|---|
| a note says machines are off, or the log says `engine changes NOT applied` | the game is not the build the loader is made for (line 2 of the log says which build you have). Machines, the spawner and code mods need that build. After a game update, wait for a loader update, or switch to a branch that still has the old build. See [GAME_VERSIONS.md](GAME_VERSIONS.md) |
| a note says a mod is "made for another version of Dirt Town" | its `mod.toml` has a `game = [...]` line without your build: wait for an update of that mod |
| your machine is not in the store | the row has no `price`, or it was skipped (see above), or the game is not the loader's build |
| it is in the store but looks and drives like the stock machine | the game did not get your `machines/<class>_<kind>.toml`. Look for its `read` and `override` lines |
| it has the stock model | the `[mesh] file` in your machine file still names the stock model |
| it spawns and falls through the ground, flips, or jumps | the spec: a mass, an axle position or `mesh_offset` far from the stock values. Change a few numbers at a time |
| you fall through its deck, dirt falls through its bed | its walk file was made for another version of the model. `python dt_walk.py check` ([MODELS.md](MODELS.md#6-walk-files)) |
| wheels or other parts do not move, or turn about the wrong point | part names or pivots. `python dt_mesh.py info` ([MODELS.md](MODELS.md#3-parts)) |
| the game stops with a message about a kind or class | something asked the game to spawn a machine by its row name. The kind the game wants is the class (`bale_trailer`); the row name is only the machine's name |

## Settings (mod_configs)

| log line | what it means |
|---|---|
| `mod_configs: wrote my_mod.ini with its defaults` | first start with your mod: the file is made from your `[[setting]]` rows |
| `mod_configs: added N new setting(s) to my_mod.ini` | a new version of your mod declares more settings |
| `mod_configs: my_mod.ini changed: read it again` | the player saved the file: read live, no restart |
| `mod_configs: my_mod.ini: "x = y" is not a key it knows: ... stays` | not a key name. The key list is in [CODE_MODS.md](CODE_MODS.md#settings-and-keys) |

## Code mods

| log line | what it means and what to do |
|---|---|
| `code mod loaded: ...\my_mod.dll` | loaded |
| `code mod FAILED to load (error 126): ...` | a DLL it needs is missing. Build with `/MT` so the C runtime is inside |
| `code mod FAILED to load (error 193): ...` | a 32-bit DLL. Build 64-bit |
| `kit: the ... is not what was expected: no <event>` | that event is off on this game build; `Subscribe` returns 0 for it |
| `<mod>: ...` lines | your own `ml->Log` lines |
| a callback faulted | logged the first three times; after five faults the loader stops calling it. Guard your reads of game memory with `__try` / `__except` |

More in [CODE_MODS.md](CODE_MODS.md#threads-timing-and-faults).

## Maps

| log line | what it means |
|---|---|
| `sites: installed my_map.toml -> ...` | copied into the player's sites folder |
| `sites: no player profile yet (first start of the game), waiting for it` | first start on this PC: the site is copied once the game made the profile |
| `sites: ... uninstalled (its mod folder ... is gone)` | the mod was removed, its unchanged site files too |

## Still stuck

Open an [issue](https://github.com/veilednet/DirtTownModLoader/issues) with your `mods\modloader.log`, your
and your `mod.toml` (the log has your game build and branch).
