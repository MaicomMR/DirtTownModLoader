# Modder mode

The loader is two things: a mod loader for players, and a set of tools for people who make mods. Players only
need the first. The tools stay off until you turn on **modder mode**.

## Turning it on

In `mod_configs\mod_loader.ini` (next to `dirttown.exe`; the loader writes the file on the first start):

```
modder mode = true
```

Restart the game. `mods\modloader.log` says `modder mode on`.

## What it turns on

| Tool | Setting (only read with modder mode on) | Default |
| --- | --- | --- |
| The inspector: the site's machines and their memory, live ([INSPECTOR.md](INSPECTOR.md)) | `inspector key` | `Ctrl+F6` |
| Hot reload of code mods ([HOT_RELOAD.md](HOT_RELOAD.md)) | `hot reload` | `true` |

With `modder mode = false` (the default) neither works, whatever these settings say: no extra keys, no windows,
DLLs load the normal way.

## What it does not change

Everything mods use works the same in both modes, so a mod you test in modder mode behaves the same for players:
the F10 spawner, code mods, mod settings, maps, and the Luau tables a mod's scripts use (`loader`, `world`,
`terrain`, `store`, including `loader.show`, `loader.marker` and `loader.gauge`). Those draw only what a mod asks
for. The offline tools in `tools\` (`dt_check.py` and the others) run outside the game and need no setting.

Tell your players to leave modder mode off.
