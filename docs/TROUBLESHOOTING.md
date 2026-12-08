# Troubleshooting a mod

Almost every problem shows up in **`Dirt Town\mods\modloader.log`**. The loader writes it fresh every time the game
starts. Open it with Notepad after the game has run (keep the game open, or start it again: the log is rewritten).

## The game does not start or closes at once

Copy `mods\modloader.log` **before** you start the game again: every start makes it fresh.

| what the log shows | what it means |
|---|---|
| no log, or an old one | the loader never ran: `version.dll` is not next to `dirttown.exe`, or Windows blocked it (right-click > Properties > Unblock) |
| the last line is `CRASH: exception 0x... at my_mod.dll+0x...` | that mod's code crashed. Park it (`_` in front of its name) and send the log to its maker |
| `CRASH: ... at version.dll+0x...` | the loader crashed. Send the whole log in an issue |
| `CRASH: ... at dirttown.exe+0x...` | the game crashed. Park all mods and try again; if it still crashes without mods it is the game (Verify integrity of game files) |
| it ends without a `CRASH` line | the game was closed from outside (antivirus, overlay, another mod loader). Check that only one `version.dll` / loader is in the game folder |

`0xC0000005` is an access violation (code read or wrote memory it should not); the log adds the address.

## Windows Defender or another antivirus removed version.dll

Some antivirus programs guess at any `version.dll` next to a game, because that is how loaders like this one get in.
Windows Defender's guess for loader 2.1.3 was `Program:Win32/Contebrew.A!ml` (the `!ml` means a machine-learning
guess, not a known threat). 2.1.4 and newer scan clean with Defender here. If yours is flagged:

1. Download the newest loader from the Nexus page (Nexus scans every file).
2. Windows Security > Virus & threat protection > Protection history: pick the entry and Restore it, or add the
   game folder under Exclusions.
3. Report it as a false positive at https://www.microsoft.com/wdsi/filesubmission (pick "Software developer" or
   "Home customer", "Incorrectly detected"), so the next signature update knows the file.

The loader changes no files on disk, has no network code, and its source is public.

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
| *(nothing about your mod)* | its name starts with `_` or `.` (parked), or it is more than three folders deep. Since 2.1.4 a mod one or two folders too deep (`mods\MyMod\my_mod\mod.toml`) is found: the log says `is a folder in a folder` |
| *(the game's MODS button lists it as refused: `mod.toml: format is missing`)* | it is in the game's own mods folder (`AppData\Roaming\Dirt Town\<id>\mods`), which only takes mods in the game's own format. Mods for this loader go in `mods` next to `dirttown.exe`. Since 2.2.1 the loader moves them there at the next start: the log says `was in the game's own mods folder ... moved to` |
| `mods: X is a mod for this loader in the game's own mods folder (...), and mods\X is there too` | the same mod is in both folders: the one in `mods` next to `dirttown.exe` is used. Delete the one in AppData |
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
| `kit mod X: catalog Y skipped: too many catalog entries (87 at most)` | all installed mods together have more than 87 rows (loaders before 2.2.2: 24). The game walks 127 shop rows at most, 40 of them its own |
| `kit mod X: trailer Y: the F6 menu spawns trailers whose row name has at most 8 characters` | shorten the trailer's row name ("F6 menu" is the log's old name for the spawner's order path, now F10) |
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

## The F10 spawner

| what you see | why |
|---|---|
| "get out of the machine first" | staging: the game only brings machines to you on foot. Step out and order again |
| "no longer yours, but it stays" after Remove | a machine the site started with: the game always keeps those. It is no longer yours |
| "removed: off the site and no longer yours" | the machine is gone from the site and the save |
| "this site has no forward station" | pick Bring to me instead of At the station |
| "no room, the site has its 16 buckets and beds" | the game's own limit for that kind (buckets, beds, hoppers). Remove one, or set `no machine limit = true` (public) |
| a row spawns nothing and the note says why | the game's own order refused it. Read the note; `modloader.log` has a `kit:` line for each order |

**Self-test for testers and mod makers.** In a new site, on foot, put a file named `spawner_test.txt` in the `mods`
folder (empty, or with the word `attachments` in it to test those rows too). Within a second the spawner brings and
removes every machine and trailer row one by one (about 7 seconds each), and writes `mods\spawner_test_result.txt`: one line per
row with PASS or FAIL and what came and went, then `done: N PASS, N FAIL`. The same lines are in `modloader.log`
(`spawntest:`). Rows the game itself never spawns on staging (tracked carrier, tipping trailer, wheel loader
bucket, angle plow, pallet forks, jib) are listed as SKIP, not FAIL. The file is renamed to `spawner_test.done`, so it runs once. Use a new site you do not mind: it adds and removes
machines in it. Leaving the site stops the test.

## Dirt falls through a truck or trailer

The game gives loose dirt and gravel **1024 collision boxes** for all the machines on a site together. A site with
a lot of machines goes over that (Cedar Creek's starting fleet does), and then the machines past the 1024th, often the
ones brought out last, hold no dirt: it falls straight through them. The game's own log
(`%APPDATA%\Dirt Town\dirttown.log`) says so once:

```
grains: 1357 collider boxes for 1024 solver slots, the last 333 are not colliders: ...
```

Send back machines you do not use at the forward station, then bring the truck or trailer out again. This is the
game's limit; neither the loader nor a mod can raise it.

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

## Machines on staging (the game's own format)

| log line / what you see | what to do |
|---|---|
| `kit mod X: N catalog entries not used: this game has its own mods ...` | `[[catalog]]` rows only work on public 9b728dc85f75. On staging, ship the machine in the game's own format in an `official\` folder: [OFFICIAL_MODS.md](OFFICIAL_MODS.md) |
| `mod X: its machines in the game's own format -> <folder>` | copied to the game's mods folder; the game's MODS page lists it |
| `mod X: the game loads its machines itself; the loader's version of it is not loaded` | normal: on staging the whole mod is handed to the game, and its loader parts (DLL, files) are not loaded. Put those in a second mod folder |
| `mod X: <folder> is in the game's mods folder already, not from the loader: left as it is` | a folder of that name is there that the loader did not make (a hand copy). Delete it, or give yours another name |
| `mod X: the game's mods folder is not there yet` | the game makes it on its first start: start the game once more |
| the MODS page says a mod was refused | the game's own check. The reason is in `%APPDATA%\Dirt Town\<account>\log\run.*.log`, lines starting `mod:`. Check it against the limits in [OFFICIAL_MODS.md](OFFICIAL_MODS.md#the-games-limits) |
| a friend cannot join your session | every player needs the same mods, file for file: compare the content codes on the MODS page. On staging 0.2.0 both must be on 0.2.0 |

## Still stuck

Open an [issue](https://github.com/veilednet/DirtTownModLoader/issues) with your `mods\modloader.log` and your
`mod.toml` (the log has your game build and branch).
