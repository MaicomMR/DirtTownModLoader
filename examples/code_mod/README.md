# Code mod example: Hello

The smallest useful code mod: it subscribes to the `tick` event, reads a hotkey from its settings file, shows a
note at the top of the screen and a paper card at the bottom, and writes to the loader's log.

```
code_mod\
  src\hello.cpp       the code (includes sdk/modloader.h)
  mod\mod.toml        what goes into mods\hello\ next to hello.dll: events = ["tick"] and one [[setting]]
  README.md           this file
```

## Build

You need Visual Studio 2022 or newer with the "Desktop development with C++" workload. Open an
**x64 Native Tools Command Prompt for VS**, go to this folder and run:

```bat
if not exist build mkdir build
cl /nologo /O2 /MT /EHa /std:c++20 /DNDEBUG /W3 /I..\..\sdk src\hello.cpp /Fobuild\ /LD /Fe:mod\hello.dll /link user32.lib
```

That makes `mod\hello.dll` (the `.lib` and `.exp` next to it are not needed). It must be a 64-bit DLL. `/MT` links the
C runtime into the DLL, so players need nothing else installed.

## Install and try it

1. Make the folder `Dirt Town\mods\hello\` and copy `mod\mod.toml` and `mod\hello.dll` into it. The folder name
   matters: the code calls itself `"hello"`, and that is the name the loader knows the mod by (its settings are in
   `mod_configs\hello.ini`).
2. Start the game (on one of the builds the loader knows: events need it) and load a site.
3. Press **Ctrl+H**. A note at the top says where you are, and a card at the bottom shows the key for 4 seconds.
4. `Dirt Town\mod_configs\hello.ini` now holds `say hello = Ctrl+H`. Change it to `F7`, save, and F7 works within a
   second, no restart.
5. `Dirt Town\mods\modloader.log` has the mod's lines:

   ```
   hello: events tick
   code mod loaded: .../mods/hello/hello.dll
   hello: ready: Ctrl+H says hello in a site
   hello: said hello; you control ...
   ```

## What to look at in hello.cpp

- `MLBind()` returns null when the game runs without the loader 2.0: the mod then does nothing.
- `Subscribe` returns 0 when the event's hook is not in: the event is missing from `events = [...]`, the game is not
  the loader's build, or the game's code there is not what the loader knows.
- `KeyPressed` is true once per key press; `KeyName` gives the key as the player set it, for on-screen text.
- A card (`ml->Card`) must be handed in every tick (or frame) it should show; it goes away a moment after the last.

More: [CODE_MODS.md](../../docs/CODE_MODS.md).
