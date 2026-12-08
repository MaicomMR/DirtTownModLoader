# Data mod example

The smallest useful data mod: one file that replaces one of the game's files.

```
data_mod\
  mod.toml                  name, version, the loader it needs
  ui\machines\dozer.jpg     replaces the game's ui/machines/dozer.jpg (the dozer's picture)
  README.md                 this file (never served to the game)
```

## Try it

1. Install the Dirt Town Mod Loader (`version.dll` next to `dirttown.exe`).
2. Copy this `data_mod` folder into `Dirt Town\mods\`, so you have `Dirt Town\mods\data_mod\mod.toml`.
3. Start the game and open the store (the machine station on staging): the dozer's picture is a paper card that says "DATA MOD EXAMPLE".
4. `Dirt Town\mods\modloader.log` shows it:

   ```
   mod folder .../mods/data_mod
   kit mod Data mod example 1.0: 1 file(s), 0 site edit(s), 0 catalog entries, 0 exe patch(es)
   override ui/machines/dozer.jpg -> .../mods/data_mod/ui/machines/dozer.jpg (ok)
   ```

   (the `override` line shows up when the game reads the picture.)

To remove it, delete `mods\data_mod` (or rename it to `_data_mod`).

## Make it yours

- Any file the game reads can be replaced the same way: put your file at the same path, next to `mod.toml`. The
  log's `read <path>` lines list every path the game reads.
- A new path adds a file the game did not have (a new machine's `machines/<class>_<kind>.toml`, its mesh, its store
  picture).
- To add a machine to the store and the F10 spawner, add a `[[catalog]]` row: see
  [MAKING_MODS.md](../../docs/MAKING_MODS.md).
- The picture is 640 x 480, like the game's own store pictures.

This works on any build of the game: file mods do not need the loader's engine changes.
