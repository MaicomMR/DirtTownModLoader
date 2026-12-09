// Support for mods made for the Dirt Town Spawn Menu kit (Nexus 62): mods/<mod>/mod.toml with the
// game files next to it, [[site_edit]], [[catalog]], [[byte_patch]], needs = [...], enabled = false.
// The kit rewrites dirttown.exe and data.pack; the loader does the same things in memory instead.
#pragma once
#include <filesystem>
#include <map>
#include <string>

namespace kit {
using LogFn = void (*)(const char* fmt, ...);

// Data side. Finds kit-style mods (mods/<mod>/mod.toml, and DirtTownSpawnMenu/mods/<mod>/mod.toml), adds
// their files to `over` ("machines/x.toml" -> absolute path) and writes edited copies of the game files
// their site edits and catalog entries change (into mods/.cache) and adds those too. Call it after the
// loader's own override scan: its entries go on top.
void LoadMods(const std::filesystem::path& game, std::map<std::string, std::string>& over, LogFn log);

struct SpawnerReplacement { std::string display, mod; };
// A staging machine override can supply a label for its existing F10 row.
const SpawnerReplacement* FindSpawnerReplacement(const char* id);

// Engine side, in memory: the kit's changes to dirttown.exe (machine variants, a spec per variant, the mods'
// catalog rows, the F6 spawn menu...) for the game build the kit knows. Only when LoadMods found a kit mod.
void PatchGame(LogFn log);
}
