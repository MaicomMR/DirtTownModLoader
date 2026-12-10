# Hot reload for code mods

Rebuild your code mod's DLL while the game runs, and the loader swaps the new build in within a second. You don't
need to restart the game or reload the site.

## Turning it on

In `mod_configs\mod_loader.ini` turn on [modder mode](MODDER_MODE.md); hot reload is on with it (set `hot reload = false` to keep it off):

```
modder mode = true
```

Then restart the game once. It's off by default because players don't need it.

## What happens

- At start, every `mods\<mod>\*.dll` is loaded from a copy in `mods\.cache\hot\` (`my_mod.1.dll`, `my_mod.2.dll`,
  ...). The DLL in your mod folder isn't held open, so your build can overwrite it. A `.pdb` next to it is copied
  too, so a debugger still finds your symbols.
- The loader looks at each DLL twice a second. When one changes and has stood still for 0.3 s, it:
  1. calls your old build's `MLUnload` export, if it has one;
  2. drops every event callback the old build subscribed (their slots are reused);
  3. takes out the Luau functions it added with `LuauFunction`, so the new build can add them again;
  4. frees the old build, loads the new one from a fresh copy, and shows "Reloaded my_mod.dll" at the top of the
     screen. `mods\modloader.log` has a line for each step.
- Your new build's `DllMain` runs as at start: bind, subscribe, add your Luau functions.

## What your mod should do

```c
// optional: called just before the old build is freed. Stop threads, close files, free the mouse.
__declspec(dllexport) void MLUnload(void) {
    g_running = 0;
    if (g_ml) g_ml->FreeMouse("my_mod", 0);
}
```

- Keep state you want to survive a reload in a file or in `SetSetting`. Globals start fresh.
- Don't start threads you can't stop in `MLUnload`: a thread still running in the old build after it's freed
  crashes the game.

## What can't be reloaded

- **A mod that used `HookCall`.** Its hooks are written into the game's code and point into its build, so that
  build stays loaded. The loader logs why and shows "Restart to load the new my_mod.dll". To work on hooks with
  hot reload, keep the hook in a small DLL that calls into a second DLL you reload yourself.
- **Luau functions in scripts already running.** A machine's scripts keep the functions they got when they started.
  If your old build added any, it stays loaded so those calls stay valid. Scripts started after the reload (a new
  machine, a site load) get the new build's functions.
- **The game's own mods (`official\` folders, format 2).** The game reads them only at start. Check them before
  you start the game with `tools\dt_check.py` (see [the tools](../tools/README.md#dt_checkpy)).
