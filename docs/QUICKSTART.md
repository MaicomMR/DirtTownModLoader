# Quick start: your first mod

Three short steps, each a working mod: a picture swap, then a new truck in the store, then a zip to share. No
programming and no 3D modelling. Takes about 15 minutes.

You need:

- Dirt Town with the Mod Loader installed (`version.dll` next to `dirttown.exe`). Part 1 (a picture) works on every
  build. The truck in part 2 is a `[[catalog]]` machine: that is the public build 9b728dc85f75. On staging
  d688fe6ae923 and 6567e33bb70c machines are made in the game's own format instead, see [OFFICIAL_MODS.md](OFFICIAL_MODS.md)
- [Python 3](https://www.python.org/downloads/) for the tools (on Windows tick "Add python.exe to PATH" when you
  install it)
- A text editor (Notepad works; [Notepad++](https://notepad-plus-plus.org/) or VS Code are nicer) and a picture
  editor

## 0. Get the tools and the game's files

1. Download this repository (green **Code** button > **Download ZIP**) and unzip it anywhere. You only need its
   `tools` folder.
2. Copy `tools\dt_files.py` into your Dirt Town folder (where `dirttown.exe` is). In Steam: right click Dirt Town >
   Manage > Browse local files.
3. In that folder, click the address bar, type `cmd`, press Enter. A command window opens there.
4. See what the game has:

   ```
   python dt_files.py list machines/
   ```

   This lists every machine file, for example `machines/hooklift.toml` (the hook truck) and `machines/dozer.toml`.

`dt_files.py` only reads `data.pack`. It never changes it. More in [GAME_FILES.md](GAME_FILES.md).

## 1. Replace a picture

1. Make your mod's folder: `Dirt Town\mods\my_first_mod\`. The folder name is your mod's id: lower case, no
   spaces.
2. In it, make a text file `mod.toml`:

   ```toml
   name = "My first mod"
   version = "1.0"
   loader = "2.0"
   ```

3. Get the hook truck's store picture out of the game:

   ```
   python dt_files.py get ui/machines/hooklift.jpg --out mods\my_first_mod
   ```

   That gives `mods\my_first_mod\ui\machines\hooklift.jpg`, at the same path as in the game.
4. Open it in your picture editor, draw on it, save it (keep it 640 x 480, a baseline JPG: most editors write
   that unless you pick "progressive").
5. Start the game and look at the hook truck's picture where you buy machines (the store on public, the forward
   station on staging): it is yours.
6. Open `Dirt Town\mods\modloader.log`. You should see:

   ```
   mod folder ...\mods\my_first_mod
   kit mod My first mod 1.0: 1 file(s), 0 site edit(s), 0 catalog entries, 0 exe patch(es)
   override ui/machines/hooklift.jpg -> ...\mods\my_first_mod\ui\machines\hooklift.jpg (ok)
   ```

That is how every file mod works: **your file at the game's path replaces the game's file.** Pictures, sounds,
settings files, machine files. Change your files and restart the game to see the change.

## 2. Add a truck to the store

**Public build 9b728dc85f75 only.** On staging the loader ignores `[[catalog]]` rows (the log says
`catalog entries not used: this game has its own mods`). There, make the truck in the game's own format instead:
[OFFICIAL_MODS.md](OFFICIAL_MODS.md), starting from the `flat_trailer` example in the game's mod kit.

Now a new machine: a stronger hook truck, sold next to the stock one. It uses the stock model, so there is nothing
to model. This is a **variant**: the hook truck class with a file of its own.

1. Copy the hook truck's file out:

   ```
   python dt_files.py get machines/hooklift.toml --out mods\my_first_mod
   ```

2. Rename `mods\my_first_mod\machines\hooklift.toml` to `hooklift_strong.toml`. The name is always
   `<class>_<kind>.toml`: class `hooklift`, kind `strong`.

   Important: if you leave a file called `hooklift.toml` in your mod, it replaces the stock hook truck's file and
   changes every hook truck in the game. That is a different kind of mod.

3. Open `hooklift_strong.toml` and change a few numbers in `[drive]`, for example:

   ```toml
   engine_torque = 2800        # was 2000
   max_speed = 26              # was 22
   ```

   Leave `[mesh] file = "hooklift.mesh"` as it is: that is the stock model.

4. Add the row to the bottom of your `mod.toml`:

   ```toml
   [[catalog]]
   name = "hooklift_strong"         # the row name; machines of it are hooklift_strong, hooklift_strong_2...
   display = "Strong hook truck"    # what players see
   class = "hooklift"               # the game class it is built on
   kind = "strong"                  # loads machines/hooklift_strong.toml from your mod
   type = "machine"                 # the spawner's Machines tab
   carried = "tipper"               # it comes with a dump body on the hook, like the stock one
   price = 160000                   # in the store at this price
   tagline = "The hook truck with a bigger engine."
   ```

5. Give it a store picture: copy `ui\machines\hooklift.jpg` to `ui\machines\hooklift_strong.jpg` in your mod (and
   change it). Without one, the store shows the class's picture.
6. Your mod now looks like this:

   ```
   mods\my_first_mod\
     mod.toml
     machines\hooklift_strong.toml
     ui\machines\hooklift.jpg            (from step 1)
     ui\machines\hooklift_strong.jpg
   ```

7. Start the game and load a site. Your truck is:
   - in the **store**, at its price
   - in the **F10 spawner**, Machines tab, under "From mods". Pick it and press Bring to me
   - in your saves, like any machine

   The log says `kit mod My first mod 1.0: 3 file(s), 0 site edit(s), 1 catalog entry, 0 exe patch(es)`. If
   something is wrong, a line says `catalog hooklift_strong skipped:` and why. See
   [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

Next steps from here: your own model ([MODELS.md](MODELS.md)), a dump body that only tips (`dump_only = true`),
another engine sound (`voice = "hauler"`), trailers. All in [MAKING_MODS.md](MAKING_MODS.md).

## 3. Pack it to share

1. Make a folder `MyFirstMod_1.0`, and in it `mods\my_first_mod\` with your files. So the zip holds
   `mods/my_first_mod/mod.toml` and so on.
2. Add a `README.txt` in `mods\my_first_mod\`: what it does, that it needs the Dirt Town Mod Loader (the version
   in your `loader` line or newer), and the game build you tested on (line 2 of `mods\modloader.log`).
3. Zip it: open `MyFirstMod_1.0`, right click its `mods` folder > Send to > Compressed (zipped) folder, and rename
   the zip to `MyFirstMod_1.0.zip`. Open the zip to check: the first thing in it must be the `mods` folder.
4. Test the zip: move your folder out of `mods`, drop the zip into `mods`, start the game.

Players install it by dropping the zip into `mods`, or by dragging its `mods` folder into the game folder. Never
put `version.dll` or anything from `mod_configs` in your zip.

## What next

- [MAKING_MODS.md](MAKING_MODS.md): everything a data mod can do, step by step
- [GAME_FILES.md](GAME_FILES.md): which game file does what
- [MODELS.md](MODELS.md): your own 3D models
- [CODE_MODS.md](CODE_MODS.md): code for keys, windows and new behaviour
