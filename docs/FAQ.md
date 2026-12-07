# FAQ

Questions players ask about the Dirt Town Mod Loader. For making mods, see [MAKING_MODS.md](MAKING_MODS.md).

## Installing

**What do I download?**
The loader's zip, `DirtTownModLoader_2.0.4.zip`, from the
[GitHub releases](https://github.com/veilednet/DirtTownModLoader/releases/latest) or its [Nexus Mods page](https://www.nexusmods.com/dirttown/mods/87). Then the mods you want, each as its own zip.

**Where does it go?**
Unzip it into the game folder (Steam > right-click Dirt Town > Manage > Browse local files), so that `version.dll`
sits right next to `dirttown.exe`. Not in a sub-folder, not in `mods`.

**What else is in the loader's zip?**
`mods\mod_loader\` with the readme, the mod format notes, the SDK header for code mods, and a spare copy of
`version.dll` in `mods\mod_loader\loader\`. The spare copy is what puts the loader back if an old mod zip replaces
it with an older one.

**How do I know it is running?**
When the game starts, a slip at the top of the screen says "Mod Loader 2.0.4 loaded - N mods", and the main menu's
bottom line says "Mod Loader active - v2.0.4 - N mods installed". On any game build,
`Dirt Town\mods\modloader.log` is written at every start.

**How do I install a mod?**
Drop its zip into `Dirt Town\mods\` as it is. Or open the zip and drag the `mods` folder in it into the game
folder. Both work. Then start the game.

**Windows asked whether to replace version.dll when I unzipped a mod.**
Some older mod zips (made before 2.0) carry their own copy of the loader. Either answer is fine: at the next start
the newest copy of this loader puts itself back.

## Game branch

**Which branch do I need?**
Either. Public and staging are the same game build since 2026-12-07 (0.1.0 9b728dc85f75), and that is the build the
loader is made for. The loader goes by the build, not the branch name. More in [GAME_VERSIONS.md](GAME_VERSIONS.md).

**F10 does nothing.**
The spawner, like mod machines, needs the game build the loader is made for. On another build the loader shows a
message once, if a mod you installed needs it. The first lines of `mods\modloader.log` say which build and branch
you have.

**The game updated and my machines are gone.**
The machine features are made for one build of the game. When Steam updates it, they switch themselves off (with a
message) until a loader update for the new build is out. Map and file mods usually keep working. Your saves are fine. If
one of the branches (public or staging) still has the old build, you can switch to it meanwhile: Properties > Betas.

**The message says this Dirt Town "is not the build this mod loader is made for".**
Either the game was updated, or another tool changed `dirttown.exe` on disk. To restore the game's own files: Steam >
right-click Dirt Town > Properties > Installed Files > Verify integrity of game files.

## Using mods

**Where is the spawner?**
Load a site and press **F10**. Pick a tab (Machines, Attachments, Trailers), pick how it comes (Bring to me, At the
station), and press Spawn on a row. What you spawn is yours, as if you bought it.

**Can I change the F10 key?**
Yes: `Dirt Town\mod_configs\mod_loader.ini`, line `spawner menu = F10`. Write another key after the `=`, for
example `F9` or `Ctrl+F10`, and save.

**What is "no machine limit"?**
The game stops at 16 buckets, beds and hoppers on a site. With `no machine limit = true` (the default, in
`mod_configs\mod_loader.ini`) a site takes any number of machines; containers past the 16th work but do not carry
dirt. Set it to `false` to keep the game's limit, then restart the game.

**Where do mod settings go?**
In `Dirt Town\mod_configs\` (next to the `mods` folder, not inside it): one `.ini` file per mod that has settings,
named after the mod's folder, for example `heavy_haul.ini`. The loader writes it the first time the game starts
with that mod. Open it in Notepad, change what is after the `=` sign, save. The game picks it up within a second.

**I broke a settings file.**
Delete it. The loader writes it again with the defaults at the next start. A line it cannot read keeps its default,
and `mods\modloader.log` says which line.

**How do I turn a mod off without deleting it?**
Put `_` in front of its name: `_HeavyHaul_2.0.zip` or `mods\_heavy_haul`. Take the `_` away to turn it on again.

**How do I update a mod?**
Replace its zip with the new one. If you unzipped it into a folder, replace the folder. Your settings in
`mod_configs` stay.

**I installed a mod but it doesn't show up.**
- `version.dll` must be right next to `dirttown.exe`.
- The mod's zip or folder must be directly in `mods`, and its name must not start with `_` or `.`.
- Machines need the game build the loader is made for (the log's second line says which build you have).
- A mod with a `game = [...]` line loads only on those builds; the log says when it was skipped.
- If you have the same mod as a folder and as a zip, the folder is used.
- Open `mods\modloader.log`: it lists every mod folder found, and every mod or row that was skipped, with the reason.

**A message box came up when I started the game.**
It explains one problem (a mod needs a newer loader, a zip is damaged, something is made for another mod loader, or
the game build). Each message is shown once. To see them again, delete `mods\modloader_notices.txt`.

**What is `mods\.unpacked`?**
Where zipped mods are unpacked. The loader manages it: a zip is unpacked again only when it changes, and its copy is
removed when you delete the zip. You can delete the whole folder; it is rebuilt at the next start. `mods\.cache` is
the same kind of folder for edited game files.

## Other loaders and tools

**Can I use this together with another mod loader?**
No. Each Dirt Town mod loader is a `version.dll` next to the game, and only one file can have that name. If you
switch, mods made for the other loader may not load here: see [COMPATIBILITY.md](COMPATIBILITY.md).

**Do mods made for the Spawn Menu kit work?**
Yes, without the kit's installer: put the mod's folder in `mods`. The kit's long-nose hook truck and water tank work
here.

**Will my mods from another loader work?**
Data mods laid out by game path with a `mod.toml` usually do. Plugins for another runtime and locked packs do not.
The loader tells you once about what it cannot read. Details in [COMPATIBILITY.md](COMPATIBILITY.md).

## Safety, saves, multiplayer

**Is it safe?**
It changes nothing on disk: `dirttown.exe` and `data.pack` stay exactly as Steam installed them. It only changes
the game in memory while it runs, and only after checking that each place it changes is what it expects; anything
that does not match stays off. The source is public, and you can build it yourself. Some antivirus programs are wary
of any `version.dll` next to a game, because that is how loaders like this get in.

**Does it go online?**
No. The loader has no network code.

**Does it touch my saves?**
No. Saves stay in your profile's saves folder and the loader does not write to them. Machines from mods are saved by
name; if you remove a mod, its machines load as the game class they were built on, and become the mod's machines
again when the mod is back. Water in a water tank is not saved.

**What happens to a map when I remove its mod?**
At the next start with the loader, the site files it copied into your profile are removed again, so the site
leaves your list. Files you changed in the editor are kept, and so are your saves. If you remove the loader first,
the copied site stays in your list: delete its folder from `%APPDATA%\Dirt Town\<player id>\sites\` yourself.

**Does it work in multiplayer?**
It was made and tested in single player. If you play together, everyone should run the same loader version and the
same mods.

## Updating and removing

**How do I update the loader?**
Unzip the new loader's zip into the game folder, over the old one. Mods do not need to be reinstalled.

**How do I remove everything?**
Delete `version.dll` next to `dirttown.exe`. The game then runs without mods; it does not read the `mods` folder by
itself. Delete `mods` and `mod_configs` too if you want them gone.

## Problems

**The game crashes or something is wrong with a mod.**
1. Park all mods (`_` in front of each name) and start the game. If it runs, turn them on again one at a time.
2. Read `Dirt Town\mods\modloader.log`: look for `FAILED`, `skipped`, `CONFLICT` and `not what was expected`.

**How do I report a bug?**
Open an issue at https://github.com/veilednet/DirtTownModLoader/issues (or post on the Nexus page). Include:
- `Dirt Town\mods\modloader.log` from a start where the problem happened (it is written fresh at every start, so copy
  it before you start the game again);
- the list of mods in `mods` (the log already has your game build and branch);
- what you did and what happened.
