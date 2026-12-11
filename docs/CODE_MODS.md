# Code mods: the SDK

A code mod is a Windows DLL in a mod's folder. The loader loads it when the game starts and calls it at the moments
it asks for ("events"). The mod never patches the game's code itself: the loader owns every change to the game, so
two mods can never fight over the same bytes, and when the game updates only the loader has to follow.

Where no event fits, or on a game build the events are not ported to, a mod can ask the loader
to hook one call of the game for it: [`HookCall`](#hooking-a-call-hookcall) (loader 2.0.3). The loader still writes
the bytes, checks them first and chains mods that hook the same call.

Everything a code mod needs is in [`sdk/`](../sdk):

| file | what it is |
|---|---|
| `sdk/modloader.h` | the API: events, `MLApi`, `MLCard`, `MLImGui`, `MLBind()`. Plain C, any compiler |
| `sdk/paper.h` | optional, C++: draw your own windows in the loader's paper look with the game's Dear ImGui |
| `sdk/imconfig_game.h` | the Dear ImGui build settings that match the game's (only for mods that draw) |
| `sdk/vehicle_wheels.h` | contract for the experimental [physical wheel-steering extension](../examples/vehicle_wheels/README.md), mapped for game build `5c25db8fe242` |

A complete small example is in [`examples/code_mod`](../examples/code_mod).

## Contents

- [How a code mod is loaded](#how-a-code-mod-is-loaded)
- [mod.toml for a code mod](#modtoml-for-a-code-mod)
- [Binding: MLBind](#binding-mlbind)
- [Events](#events)
- [The API table: MLApi](#the-api-table-mlapi)
- [Hooking a call: HookCall](#hooking-a-call-hookcall)
- [Settings and keys](#settings-and-keys)
- [On screen: cards, notes, your own windows](#on-screen-cards-notes-your-own-windows)
- [Threads, timing and faults](#threads-timing-and-faults)
- [Building](#building)
- [A complete minimal example](#a-complete-minimal-example)
- [Checklist](#checklist)

## How a code mod is loaded

- Every `.dll` directly in a mod's folder (`mods\<mod>\*.dll`, not its sub-folders) is loaded with `LoadLibrary`
  at game start, in alphabetical order of path, on a thread of the loader's own, after the loader has set
  everything else up (the events' hooks are already in).
- A mod that is parked (`_name`), has `enabled = false`, or needs a newer loader (`loader = "x.y"`) is not loaded.
- The log says `code mod loaded: <path>` or `code mod FAILED to load (error N): <path>`. Error 126 usually means a
  DLL your mod depends on is missing: link the C runtime statically (`/MT`).
- Your mod's name for the API is **its folder name**: `mods\heavy_haul\` is `"heavy_haul"`. That name picks its
  settings file, `mod_configs\heavy_haul.ini`, and prefixes its log lines. For a zip, the folder name is the folder
  inside the zip (`mods/heavy_haul/...` in the zip gives `heavy_haul`), or the zip's own name when `mod.toml` sits at
  the zip's top. Ship your zip as `mods/<folder>/...` so the name never depends on what the player called the zip.

## mod.toml for a code mod

```toml
name = "Heavy haul"
version = "2.0"
loader = "2.0"                  # the loader that has the events you use
events = ["tick", "trailer_item", "trailer_mask", "physics_step", "machine_panel"]

[[setting]]
name = "lowboy ramps up"        # the name your code asks for
default = "PageUp"              # a key, text, a number or true / false
help = "Folds up the ramps of the nearest lowboy."   # the note above the line in the .ini
```

- **`events`** lists every event your DLL subscribes to. The loader puts a hook into the game only for events some
  installed mod lists (a few are in anyway because the loader uses them itself). An event no mod lists is not
  hooked, and `Subscribe` for it returns 0. Unknown names are logged and skipped.
- **`[[setting]]`** rows become `mod_configs\<folder>.ini`. See [Settings and keys](#settings-and-keys).
- A mod with `events` needs one of the builds the loader knows (9b728dc85f75, d688fe6ae923, 6567e33bb70c): on any
  other build the player is told once that its features are off. A mod that only uses `HookCall` needs no `events` line and loads on any build.
- **`game`** (loader 2.0.4): the game builds a mod with its own addresses is made for, `game = ["9b728dc85f75"]`.
  Leave it out when the mod only uses events and the API. See [GAME_VERSIONS.md](GAME_VERSIONS.md).

## Binding: MLBind

```c
#include "modloader.h"

static const MLApi* ml;

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID reserved) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    if (!(ml = MLBind())) return TRUE;          // no loader 2.0 (or no loader): do nothing
    ml->Subscribe("my_mod", ML_TICK, (void*)&OnTick);
    return TRUE;
}
```

`MLBind()` (inline in `modloader.h`) finds the `version.dll` in the game's folder by its full path (Windows' own
`version.dll` is loaded in the process too), and calls its export `ModLoaderApi(ML_API_VERSION)`. It returns the
loader's `MLApi` table, or null when the game runs without loader 2.0. `ML_API_VERSION` is 3 (loader 2.0.4; 2 was
2.0.3, 1 was 2.0.0 to 2.0.2). A newer loader keeps every older version of the table, so a mod built against version
1 keeps working. A mod built against a newer version on an older loader gets the version 1 table: check
`ml->version >= 2` before you use `HookCall` and `ml->version >= 3` before `game_id`, `game_version`,
`steam_branch` and `engine`; those members are not there in older tables.

Subscribing from `DllMain` is fine and is what the loader's own mods do. Keep the rest of `DllMain` light.

## Events

The names in quotes are what `events = [...]` uses. Signatures are exactly as in `modloader.h`:

| event | enum | callback | when, and on which thread | builds |
|---|---|---|---|---|
| `"tick"` | `ML_TICK` | `void (uintptr_t site)` | once per simulation step, main thread, while a site is loaded | all three |
| `"frame"` | `ML_FRAME` | `void (uintptr_t site)` | once per frame in a site, inside the game's Dear ImGui frame (the HUD): draw your windows here | all three |
| `"draw_item"` | `ML_DRAW_ITEM` | `void (uintptr_t object, uint8_t* item)` | every draw item, before it is drawn | all three |
| `"trailer_item"` | `ML_TRAILER_ITEM` | `void (uintptr_t trailer, uint8_t* item)` | a trailer's draw items | 9b728dc85f75 |
| `"trailer_mask"` | `ML_TRAILER_MASK` | `uint64_t (uintptr_t trailer, uint32_t body, uint64_t mask)` | a trailer's soil mask; return the mask to use | 9b728dc85f75 |
| `"physics_step"` | `ML_PHYSICS_STEP` | `void (uintptr_t physics)` | just before each physics step, physics thread | 9b728dc85f75 |
| `"machine_panel"` | `ML_MACHINE_PANEL` | `void (uintptr_t captures)` | the machine panel, after its DIFF row: add rows | 9b728dc85f75 |
| `"cab_screen"` | `ML_CAB_SCREEN` | `void (uint8_t* screen, void* a, void* b, int after)` | around the game's draw of the in-cab screen: `after` = 0 before it, 1 after it | all three |
| `"camera"` | `ML_CAMERA` | `void (uintptr_t camera)` | before the game's camera update | all three |

"All three" is 9b728dc85f75, d688fe6ae923 and 0.2.0 6567e33bb70c. On a build where an event is not there,
`Subscribe` returns 0: check it and leave that feature off.

Details from the header:

- **`draw_item`**: `item` holds the axes (three `float4`) at `+0`, the position (three `double`) at `+0x40`, and a
  record at `+0x7A`. It is called for every item of every model every frame: return as fast as you can for items
  that are not yours.
- **`trailer_mask`** is chained: each subscriber gets the mask the one before returned, and the last one's result
  is used. Return `mask` unchanged when the trailer is not yours.
- **`machine_panel`**: `captures` is the panel routine's captures: `+0xC0` points to the machine, `+0xB8` to the
  panel. Add rows with the game's own row routine.
- **`cab_screen`** and **`camera`** are used together by Cab Screen (the screen's texture and the camera's view).
- The `site` the loader passes to `tick` and `frame` is the game's session object: hand it to `Controlled` and
  `PlayerPos`. Both come from the game's in-site code (the simulation step and the site's HUD), so do not count
  on them on the main menu; check `site` for 0 anyway.

Pointers into the game (`site`, `object`, `trailer`, `item`, `camera`...) are the game's own objects. Their layouts
are not part of this SDK and can change with a game update; read them inside `__try` / `__except` and check what you
read.

## The API table: MLApi

All strings are UTF-8 / ASCII, `mod` is your folder name. Functions that fill `out` return the full length of the
text (like `snprintf`) and always end `out` with a 0.

| member | what it does |
|---|---|
| `int version` | `ML_API_VERSION` of this table (3 since loader 2.0.4) |
| `const char* loader_version` | this loader's version, `"2.2.0"` |
| `uint8_t* game` | `dirttown.exe`'s base address in memory |
| `void Log(const char* mod, const char* fmt, ...)` | a line in `mods\modloader.log`: `<mod>: <text>` (printf format, up to 1023 characters) |
| `int Subscribe(const char* mod, int event, void* fn)` | be called at an event; 1 = done, 0 = not available (see above). Up to 16 subscribers per event |
| `int KeyHeld(const char* mod, const char* name)` | the hotkey setting `name` is down now (and the game's window is in front) |
| `int KeyPressed(const char* mod, const char* name)` | it went down since the last time this mod asked about this name |
| `int KeyName(const char* mod, const char* name, char* out, int n)` | the key as a short chip for on-screen text: `"PgUp"`, `"Alt+I"`; `""` when it is off |
| `int Setting(const char* mod, const char* name, char* out, int n)` | the text after `=` in the `.ini` (the default from `mod.toml` when the line is missing) |
| `int SetSetting(const char* mod, const char* name, const char* value)` | writes `name = value` back into the file (the line in place, or a new line); 1 = written |
| `void Card(const MLCard* card)` | show a paper card at the bottom centre this frame |
| `void Toast(const char* text)` | a passing note: a paper slip at the top for a moment (up to 127 characters) |
| `void FreeMouse(const char* mod, int on)` | 1: the mouse is for your window, not the game's camera; 0: give it back |
| `int ImGui(MLImGui* out)` | the game's Dear ImGui context, allocator and fonts; only inside `ML_FRAME` (0 otherwise) |
| `float NoticeBottom(void)` | where notes at the top of the screen may start (y in pixels; -1: the loader's slip is still to come; 0: the top is free) |
| `uintptr_t Controlled(uintptr_t site)` | the machine you drive, or your figure on foot; 0 when none |
| `int PlayerPos(uintptr_t site, double xyz[3])` | where you are (seated: the machine's position); 1 = known |

`Controlled` and `PlayerPos` return 0 on a build the loader does not know. On staging a machine bought at the
forward station is named `delivered_<name>`: allow for that prefix when you match machines by name.
| `int MachineName(uintptr_t machine, char* out, int n)` | a machine's name, for example `"lowboy_2"`; 0 when it cannot be read |
| `int HookCall(const char* mod, uint32_t site_rva, uint32_t expected_target_rva, void* fn, void** orig)` | version 2: send one call of the game to `fn`; 1 = hooked. See below |
| `const char* game_id` | version 3: the game's build id, `"9b728dc85f75"` (`""` not found). Pick your own addresses by it. See [GAME_VERSIONS.md](GAME_VERSIONS.md) |
| `const char* game_version` | version 3: the game's version, `"0.1.0"` |
| `const char* steam_branch` | version 3: the Steam branch picked for the game, `"public"` or `"staging"` (`""` not from Steam). For messages only: go by `game_id` |
| `int engine` | version 3: 1 when the loader's engine changes are in (events fire, mod machines work); 0 on another game build |

`version.dll` also exports two plain functions for mods that do not use the SDK: `float ModLoaderNoticeBottom(void)`
and `const char* ModLoaderVersion(void)`.

## Hooking a call: HookCall

For a place no event covers, or a game build the events are not ported to, the loader hooks a call for your mod:

```c
typedef void (*CameraUpdateFn)(uintptr_t camera, float dt);
static CameraUpdateFn g_origCamera;

static void MyCameraUpdate(uintptr_t camera, float dt) {
    g_origCamera(camera, dt);               // the game's own update (or the mod that hooked this call before you)
    /* ... your change ... */
}

// in DllMain, after MLBind
if (ml->version >= 2)
    ml->HookCall("drone_cam", 0x123456, 0x0ABCDE, (void*)&MyCameraUpdate, (void**)&g_origCamera);
```

- `site_rva` is the address of a 5-byte `call` (E8) or `jmp` (E9) in `dirttown.exe`, `expected_target_rva` the
  function it goes to now, both as offsets from the game's base (`dirttown.exe+0x...`, as a disassembler shows them
  with the image based at 0).
- The loader checks that the bytes are that call before it changes anything. If not (another build of the game, a
  typo) nothing is changed, `HookCall` returns 0 and the log says what it found. So a game update cannot make your
  hook write into the wrong code; it just does not go in.
- `*orig` is set before the call is switched: your function may run right away. Call `*orig` to run the game's code.
- **Two mods on one call chain.** The second mod's `*orig` is the first mod's function, which calls the game's. The
  last one hooked is called first. Both pass the same `expected_target_rva` (the game's own function).
- **The loader's own changes are refused.** A call the loader changed itself (for an event or a machine feature) is
  not hooked and the log says so. Use the event for it, or ask for one.
- `fn` must have the exact signature of the function the game calls (the Windows x64 calling convention). Your
  function is called on whatever thread the game calls it on, without the loader's fault guard: catch your own
  faults.
- The switch is safe while the game runs: the loader changes only the call's 4-byte offset, with one locked write
  where it can, else with the game's other threads held for the moment of the write. Hook in `DllMain` (your DLL
  loads on a loader thread) or later.
- Hooks stay in until the game closes.
- You bring the addresses for the build you know. If you support several builds, pick them by `ml->game_id` (API
  version 3, loader 2.0.4) and pass that build's addresses; with `game = [...]` in `mod.toml` the loader does not
  load your mod on other builds at all. See [GAME_VERSIONS.md](GAME_VERSIONS.md).
- `HookCall` does not need an `events` line in `mod.toml`, and it works on any game build.

## Settings and keys

Each `[[setting]]` row of your `mod.toml` is a line in `Dirt Town\mod_configs\<folder>.ini`:

```ini
# Folds up the ramps of the nearest lowboy.
lowboy ramps up = PageUp
```

- The loader writes the file with your defaults the first time the game starts with your mod, and adds rows that a
  newer version of your mod declares to an existing file, without touching the player's lines. **Never ship the
  `.ini`**: an update would overwrite the player's keys.
- The game reads the file live: a saved edit counts within a second, no restart.
- Names are matched loosely: case, extra spaces and `_` versus space do not matter (`Lowboy_Ramps  Up` is
  `lowboy ramps up`).
- `Setting` returns the text; parse numbers and booleans yourself (`"true"`, `"0.8"`). Defaults in `mod.toml` may be
  written as text, numbers or booleans.
- `SetSetting` is how a mod saves something the player set in its own window (Diesel Smoke's sliders, Cab Screen's
  position).

Keys, as players write them: a letter or digit, `F1`..`F24`, `PageUp`, `PageDown`, `Home`, `End`, `Insert`,
`Delete`, `Up`, `Down`, `Left`, `Right`, `Space`, `Tab`, `Enter`, `Backspace`, `Numpad0`..`Numpad9`, `Mouse3`..
`Mouse5`, punctuation such as `` ` ``; `Ctrl+`, `Alt+`, `Shift+` in front; `Up or O` for two keys; `none` for off.

- A hotkey without Ctrl or Alt does not fire while Ctrl or Alt is held (so `Alt+I` and `I` never both fire). Shift
  held does not stop a key that does not ask for it.
- Keys only count while the game's window is in front.
- A value that is not a key keeps the default, and the log says so once.
- `KeyPressed` remembers per mod and per name whether the key was down the last time you asked. Ask every tick (or
  every frame) for keys you use, so a quick tap is not missed and a held key does not fire again.
- Show keys with `KeyName`, not your default: players change them.

## On screen: cards, notes, your own windows

**Cards** are the paper cards at the bottom centre, as Heavy Haul's ramps and straps use:

```c
MLCard c = {0};
c.title = "Lowboy ramps";       // small caps heading; also the card's identity
c.state = "Up";                 // a line under it
c.keys = 2;                     // 0..3 key chips
c.key[0] = "PgUp"; c.what[0] = "Fold them up";
c.key[1] = "PgDn"; c.what[1] = "Let them down";
c.hint = 0;                     // a small line at the bottom, or 0
ml->Card(&c);
```

Hand the card in every frame or tick it should show; it goes away about 0.3 s after the last. A card with the same
title is updated in place; up to 4 cards show at once. The loader copies the strings (title up to 47 characters,
state 111, keys 15, what 55, hint 95).

**Notes** (`Toast`) are slips at the top of the screen for a moment: "Bed up", "Straps on". One call per note.

**Your own windows**: in `ML_FRAME`, ask for the game's Dear ImGui and draw with it.

```cpp
#include "paper.h"          // includes modloader.h, imgui.h and imgui_internal.h

static void OnFrame(uintptr_t site) {
    if (!g_open) return;
    MLImGui g;
    if (!ml->ImGui(&g)) return;
    paper::Begin(g);                         // the game's context and allocator, its fonts, the paper's scale
    ImGui::SetNextWindowSize(ImVec2(420 * paper::S(), 300 * paper::S()), ImGuiCond_Always);
    if (ImGui::Begin("##mymod", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) {
        paper::Sheet();                       // the clipboard sheet behind the window
        if (paper::Title("MY MOD", "Close")) g_open = false;
        paper::Sub("Settings");
        if (paper::Button("Do it", ImVec2(0, 0), false)) { /* ... */ }
    }
    ImGui::End();
}
```

- The game is built with **Dear ImGui 1.92.9, docking branch**. Build your mod with exactly that version and with
  `sdk/imconfig_game.h` as `IMGUI_USER_CONFIG` (it changes no struct layout). A different version or config can
  crash the game. The repository has the sources in `third_party/imgui-1.92.9-docking`.
- Without `paper.h`: `ImGui::SetAllocatorFunctions(g.alloc, g.free, g.user)` once, then
  `ImGui::SetCurrentContext((ImGuiContext*)g.context)` every frame.
- `MLImGui` gives the game's fonts (`font_bold`, `font_regular`, `font_black`: Roboto; `font_mono`,
  `font_mono_bold`: Courier Prime) and `scale` (1 at 1080 lines).
- The loader puts its paper style on the context around `ML_FRAME` (no rounding, ink text, no window background), so
  your windows match the spawner. `paper.h` adds the sheet, title, buttons, rules, gauges and sliders the loader
  and its mods use.
- While your window wants the mouse, call `ml->FreeMouse(mod, 1)`; call it with 0 when the window closes.
- `frame` needs the loader's spawner to be on (it is on the loader's game build unless the game's ImGui is not what
  the loader expects); `ml->ImGui` returns 0 outside `ML_FRAME`.

## Threads, timing and faults

- Callbacks run on the game's threads: `tick` on the main thread, `physics_step` on the physics thread, `frame`,
  `draw_item`, `trailer_item`, `cab_screen` and `camera` where the game draws. Do not block, wait, or do file work
  in a callback. If two callbacks share data across threads, protect it.
- `draw_item` and `trailer_item` run many times per frame: keep them tiny.
- The API's settings, keys, cards and notes may be called from any of these threads.
- The loader calls every callback inside `__try` / `__except`. A callback that faults is logged (the first three
  times) and is no longer called after five faults. Catch your own faults too, around every read of game memory.
- `KeyPressed` and `Card` are made for being called every tick or frame.
- Your DLL is loaded on a loader thread, not the game's main thread, after the game's own DLLs are in. Subscribe in
  `DllMain` (or right after); events start coming as the game runs.

## Building

You need Visual Studio 2022 or newer with the "Desktop development with C++" workload. From an
**x64 Native Tools Command Prompt for VS**, in your mod's folder (here with the SDK two folders up):

```bat
if not exist build mkdir build
cl /nologo /O2 /MT /EHa /std:c++20 /DNDEBUG /W3 /I..\..\sdk src\*.cpp /Fobuild\ /LD /Fe:mod\my_mod.dll /link user32.lib
```

- `/MT`: the C runtime is linked in, so players need nothing else installed.
- `/EHa`: lets `__try` / `__except` and C++ code live together the way the loader's own mods use them.
- 64-bit only: the game is 64-bit.

A mod that draws with Dear ImGui also compiles the four Dear ImGui sources with the game's config:

```bat
set IMGUI=..\..\third_party\imgui-1.92.9-docking
set CFG=/I%IMGUI% /DIMGUI_USER_CONFIG="\"../../sdk/imconfig_game.h\""
if not exist build\imgui mkdir build\imgui
cl /nologo /O2 /MT /EHa /std:c++20 /DNDEBUG /W1 %CFG% /c /Fobuild\imgui\ %IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp
cl /nologo /O2 /MT /EHa /std:c++20 /DNDEBUG /W3 /I..\..\sdk %CFG% src\*.cpp build\imgui\*.obj /Fobuild\ /LD /Fe:mod\my_mod.dll /link user32.lib
```

(The path in `IMGUI_USER_CONFIG` is looked up from the folder of `imgui.h`; adjust it if your folders differ, or
give a full path with forward slashes.)

Then copy `mod\my_mod.dll` and `mod.toml` into `Dirt Town\mods\my_mod\`, start the game and read
`mods\modloader.log`.

## A complete minimal example

This is [`examples/code_mod/src/hello.cpp`](../examples/code_mod/src/hello.cpp). Its `mod.toml`:

```toml
name = "Hello"
version = "1.0"
loader = "2.0"
needs = ["hello.dll"]
events = ["tick"]

[[setting]]
name = "say hello"
default = "Ctrl+H"
help = "Shows a note with where you are, and a card with this key."
```

```cpp
#include "modloader.h"
#include <stdio.h>

static const char* const MOD = "hello";                  // the mod's folder name: mods\hello, mod_configs\hello.ini
static const MLApi* ml = 0;
static ULONGLONG g_cardUntil = 0;                         // show the card until then (GetTickCount64)

// ML_TICK: once per simulation step, on the game's main thread. Keep it short.
static void OnTick(uintptr_t site) {
    if (ml->KeyPressed(MOD, "say hello")) {
        double p[3];
        char text[120];
        if (ml->PlayerPos(site, p)) snprintf(text, sizeof text, "Hello from a mod! You are at x %.0f, z %.0f", p[0], p[2]);
        else snprintf(text, sizeof text, "Hello from a mod!");
        ml->Toast(text);

        char name[64] = "";
        uintptr_t m = ml->Controlled(site);                // the machine you drive, or your figure on foot
        if (m && ml->MachineName(m, name, sizeof name) > 0) ml->Log(MOD, "said hello; you control %s", name);
        else ml->Log(MOD, "said hello");
        g_cardUntil = GetTickCount64() + 4000;
    }
    if (GetTickCount64() < g_cardUntil) {                  // a card has to be handed in every tick it should show
        char key[24] = "";
        ml->KeyName(MOD, "say hello", key, sizeof key);
        MLCard c = {};
        c.title = "Hello";
        c.state = "The example code mod is running";
        c.keys = 1;
        c.key[0] = key;
        c.what[0] = "Say hello";
        c.hint = "mod_configs\\hello.ini changes the key";
        ml->Card(&c);
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    if (!(ml = MLBind())) return TRUE;                     // no Mod Loader 2.0: do nothing
    if (ml->Subscribe(MOD, ML_TICK, (void*)&OnTick)) {
        char key[24] = "";
        ml->KeyName(MOD, "say hello", key, sizeof key);
        ml->Log(MOD, "ready: %s says hello in a site", key[0] ? key : "(no key set)");
    } else
        ml->Log(MOD, "the tick event is not available (another game build? events = [\"tick\"] in mod.toml?)");
    return TRUE;
}
```

Bigger examples: Diesel Smoke (`tick`, `draw_item`, `frame`, a paper sheet with sliders saved by `SetSetting`) and
Cab Screen (`cab_screen`, `camera`, `frame`, `FreeMouse`, its position saved by `SetSetting`) are built exactly this
way.

## Checklist

- [ ] `mod.toml` has `loader = "2.0"` and lists every event you subscribe to.
- [ ] Your code's mod name is the folder name you ship (`mods/<folder>/` in your zip).
- [ ] `MLBind()` null: do nothing. `Subscribe` 0: log it and stay quiet.
- [ ] Keys and options are `[[setting]]` rows; no `.ini` in your zip.
- [ ] Callbacks are short, never block, and guard their reads of game memory.
- [ ] No patching of the game's code from your DLL; if you need a moment that has no event, ask for one (open an
      issue on the loader's GitHub).
- [ ] Built 64-bit with `/MT`; with Dear ImGui, exactly 1.92.9 docking with `sdk/imconfig_game.h`.
- [ ] No `version.dll` in your zip.
