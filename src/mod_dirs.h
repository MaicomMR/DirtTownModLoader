// Where mods are: one list every part of the loader reads (mod_dirs.cpp).
//
//   mods\<name>\          a mod folder
//   mods\<name>.zip       the same, still zipped: unpacked once to mods\.unpacked\ (again only when the zip changes)
//   mods\_<name>\ or .zip, mods\.<name>   parked: not loaded (rename it back to turn it on)
//
// A mod.toml may say, before its first [table]:
//   enabled = false       not loaded
//   loader = "1.9"        the oldest loader it works with: an older loader skips it and says why, once
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace mods {
using LogFn = void (*)(const char* fmt, ...);

// once, first thing at start: unpacks the zips, lists the mods
void Prepare(const std::filesystem::path& game, const char* loaderVersion, LogFn log);
// every mod folder that loads, by name (a folder before a zip of the same name)
const std::vector<std::filesystem::path>& Dirs();
// how many of those are mods a player installed: a mod.toml, an override or sites folder, or a code .dll in it
// (not the loader's own notes folder, not a folder of other files)
int Count();
// the loader's version, as Prepare was given it
const char* LoaderVersion();
// the folder of the mod named (its folder name), empty when it is not installed or turned off
std::filesystem::path Dir(const std::string& name);
// the same as a plain string with the backslash at the end ("" when not installed), for fopen
std::string DirA(const char* name);
// once the loader knows whether it updated itself (updatedTo: that loader's VersionKey, else 0): tells the player
// about mods made for other loaders and mods that need a newer loader
void Report(int updatedTo);
// SHA-256 of a file in hex, "" when it cannot be read
std::string Sha256File(const std::filesystem::path& p);
// "1.9.2" -> 10902
int VersionKey(const char* v);
// a message box (on its own thread) the player sees once per key: mods\modloader_notices.txt remembers the keys
void Notice(const std::string& key, const std::string& text);
}
