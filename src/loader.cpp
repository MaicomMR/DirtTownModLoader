// Dirt Town Mod Loader
//
// A proxy version.dll: Windows loads it from the game folder in place of the system one, it forwards
// every version.dll function to the real one, and it lets mods replace any of the
// game's data files (the ones packed in data.pack) with loose files:
//
//     <game>/mods/<mod name>/override/<path inside data>     e.g. mods/cedar_creek/override/props.toml
//
// and it loads every mod's own code: <game>/mods/<mod name>/*.dll           e.g. mods/trainer/dt_trainer.dll
//
// How: every data file the game reads goes through one function (dirttown.exe 0.1.0: +0x12d0480),
// bool ReadFile(const std::string& path, Out* out). For a path under the data folder it reads the pack;
// for any other path it reads the disk. The hook swaps in the override's absolute path when a mod has
// one, so the game's own reader loads it and nothing about the game's memory layout is assumed beyond
// the libstdc++ string the path arrives in. The function is found by its bytes, not a fixed address.
//
// It also loads mods made for the Dirt Town Spawn Menu kit (mods/<mod>/mod.toml with the game files
// next to it): their files, site edits and catalog entries, and the kit's engine changes in memory (kit.cpp).
//
// mods/modloader.log lists the mods found, every override served and (once each) every data file
// the game asked for.
#include <windows.h>
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "kit.h"
#include "mod_config.h"
#include "mod_dirs.h"
#include "ml_api.h"
#include "luau_bridge.h"

namespace fs = std::filesystem;

// ------------------------------------------------------------------ the real version.dll
// Every export of the system version.dll is forwarded: other modules in the process (Steam's client
// among them) import it by name and get this one.
static HMODULE g_real;
#define VFN(name) static FARPROC p_##name;
#define VERSION_FUNCS(X) X(GetFileVersionInfoA) X(GetFileVersionInfoByHandle) X(GetFileVersionInfoExA)     X(GetFileVersionInfoExW) X(GetFileVersionInfoSizeA) X(GetFileVersionInfoSizeExA) X(GetFileVersionInfoSizeExW)     X(GetFileVersionInfoSizeW) X(GetFileVersionInfoW) X(VerFindFileA) X(VerFindFileW) X(VerInstallFileA)     X(VerInstallFileW) X(VerLanguageNameA) X(VerLanguageNameW) X(VerQueryValueA) X(VerQueryValueW)
VERSION_FUNCS(VFN)

static void LoadReal() {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring p = std::wstring(sys) + L"\\version.dll";
    g_real = LoadLibraryW(p.c_str());
    if (!g_real) return;
#define VGET(name) p_##name = GetProcAddress(g_real, #name);
    VERSION_FUNCS(VGET)
}

#define FWD(ret, name, params, args) extern "C" ret WINAPI proxy_##name params {     return p_##name ? ((ret(WINAPI*)params)p_##name) args : (ret)0; }
typedef const char* CSTR; typedef const wchar_t* CWSTR;
FWD(BOOL, GetFileVersionInfoA, (CSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoW, (CWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoByHandle, (DWORD a, HANDLE b, LPVOID c, DWORD d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoExA, (DWORD a, CSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD(BOOL, GetFileVersionInfoExW, (DWORD a, CWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD(DWORD, GetFileVersionInfoSizeA, (CSTR a, LPDWORD b), (a, b))
FWD(DWORD, GetFileVersionInfoSizeW, (CWSTR a, LPDWORD b), (a, b))
FWD(DWORD, GetFileVersionInfoSizeExA, (DWORD a, CSTR b, LPDWORD c), (a, b, c))
FWD(DWORD, GetFileVersionInfoSizeExW, (DWORD a, CWSTR b, LPDWORD c), (a, b, c))
FWD(DWORD, VerFindFileA, (DWORD a, LPSTR b, LPSTR c, LPSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerFindFileW, (DWORD a, LPWSTR b, LPWSTR c, LPWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerInstallFileA, (DWORD a, LPSTR b, LPSTR c, LPSTR d, LPSTR e, LPSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerInstallFileW, (DWORD a, LPWSTR b, LPWSTR c, LPWSTR d, LPWSTR e, LPWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD(DWORD, VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD(BOOL, VerQueryValueA, (LPCVOID a, CSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD(BOOL, VerQueryValueW, (LPCVOID a, CWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

// ------------------------------------------------------------------ log
static std::mutex g_mx;
static FILE* g_log;
static void Log(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    vfprintf(g_log, fmt, a); fputc('\n', g_log); fflush(g_log);
    va_end(a);
}

// ------------------------------------------------------------------ overrides
static fs::path g_game;                                   // folder of dirttown.exe
static std::map<std::string, std::string> g_over;         // "props.toml" -> absolute path (utf-8)
static std::set<std::string> g_seen;

static std::string U8(const fs::path& p) { auto u = p.generic_u8string(); return std::string(u.begin(), u.end()); }
static std::string Lower(std::string s) { for (auto& c : s) { c = (char)tolower((unsigned char)c); if (c == '\\') c = '/'; } return s; }

// ------------------------------------------------------------------ one loader for every mod
// A mod may carry a copy of the loader as mods\<mod>\loader\version.dll (zipped mods too).
// At start the loader looks at every mods\*\loader\version.dll; when one is newer than itself it puts that one
// in its place (it renames itself to version.dll.old, which the next start deletes). The newest loader always
// wins, whatever order the mods were installed in, and it reads every mod the older ones did.
#define LOADER_VERSION "2.4.0"
static const char kVersionMark[] = "DT-MOD-LOADER-VERSION=" LOADER_VERSION ";";   // found in the file by the next loaders
static HMODULE g_self;
static const char* MyVersion() { return kVersionMark + sizeof "DT-MOD-LOADER-VERSION=" - 1; }   // "1.6.0;"

static int VersionKey(const char* v) {                    // "1.6.0" -> 10600 (major, minor, patch to 99)
    int a = 0, b = 0, c = 0; sscanf(v, "%d.%d.%d", &a, &b, &c);
    return a * 10000 + b * 100 + c;
}
static int FileVersion(const fs::path& p, std::string& text) {   // 0 for a loader older than 1.6 (no mark)
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return 0;
    std::string d; char buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.append(buf, n);
    fclose(f);
    const char tag[] = "DT-MOD-LOADER-VERSION=";
    for (size_t at = d.find(tag); at != std::string::npos; at = d.find(tag, at + 1)) {
        size_t v = at + sizeof tag - 1, end = d.find(';', v);
        if (v >= d.size() || !isdigit((unsigned char)d[v]) || end == std::string::npos || end - v > 16) continue;   // this search's own text
        text = d.substr(v, end - v);
        return VersionKey(text.c_str());
    }
    return 0;
}
static int UpdateSelf() {                                  // the VersionKey it updated to, 0 = none
    volatile const char* keep = kVersionMark; (void)keep;
    wchar_t me[MAX_PATH]; GetModuleFileNameW(g_self, me, MAX_PATH);
    fs::path self(me), old = self; old += L".old";
    std::error_code ec;
    fs::remove(old, ec);                                  // the one an update replaced last start
    char mineText[16]; snprintf(mineText, sizeof mineText, "%.*s", (int)strcspn(MyVersion(), ";"), MyVersion());
    int mine = VersionKey(mineText), best = mine;
    fs::path from; std::string bestText;
    for (auto& d : mods::Dirs()) {
        fs::path c = d / "loader" / "version.dll";
        if (!fs::exists(c, ec)) continue;
        std::string t;
        int v = FileVersion(c, t);
        if (v > best) { best = v; from = c; bestText = t; }
    }
    if (from.empty()) return 0;
    if (!MoveFileExW(self.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        Log("loader: %s carries loader %s (this is %s) but version.dll could not be moved aside (error %lu)",
            U8(from).c_str(), bestText.c_str(), mineText, GetLastError());
        return 0;
    }
    if (!CopyFileW(from.c_str(), self.c_str(), FALSE)) {
        DWORD err = GetLastError();
        MoveFileExW(old.c_str(), self.c_str(), MOVEFILE_REPLACE_EXISTING);
        Log("loader: could not copy loader %s from %s (error %lu); this one stays", bestText.c_str(), U8(from).c_str(), err);
        return 0;
    }
    Log("loader: updated version.dll from %s to %s (from %s); it is in from the next start of the game",
        mineText, bestText.c_str(), U8(from).c_str());
    return best;
}


static void ScanMods() {
    std::error_code ec;
    std::map<std::string, std::string> from;              // file -> the mod that gave it
    for (auto& d : mods::Dirs()) {                         // by name: a later name wins a tie
        fs::path ov = d / "override";
        if (!fs::is_directory(ov, ec)) continue;
        int n = 0;
        for (auto& f : fs::recursive_directory_iterator(ov, ec)) {
            if (!f.is_regular_file()) continue;
            std::string rel = Lower(U8(fs::relative(f.path(), ov))), mod = U8(d.filename());
            if (auto o = from.find(rel); o != from.end())
                Log("mod %s: CONFLICT, %s also comes from %s (%s wins)", mod.c_str(), rel.c_str(), o->second.c_str(), mod.c_str());
            from[rel] = mod;
            g_over[rel] = U8(f.path());
            n++;
        }
        Log("mod %s: %d override file(s)", U8(d.filename()).c_str(), n);
    }
    for (auto& [k, v] : g_over) Log("  %s <- %s", k.c_str(), v.c_str());
}

// Sites a mod ships (mods/<mod>/sites/<site>/<site>.toml) are copied into every player profile's sites
// folder (%APPDATA%/Dirt Town/<steam id>/sites/<site>/) when missing there or older than the mod's copy,
// so a site from Nexus shows in the game's site list with no manual copying. A copy the player saved from
// the editor since is newer, so it is kept; a replaced file of the player's own is kept as <file>.bak.
//
// Each site folder the loader fills gets a note, modloader-installed.txt: the mod folder it came from, then
// one line per file copied (name, size, time). When that mod folder is gone (the player deleted it to
// uninstall), the copies that are still unchanged are removed at the next start, so the site leaves the
// list. Files the player changed or added stay. Saves are kept in the profile's saves folder and are not
// touched.
//
// On the very first start of the game the profile folder does not exist yet when the loader runs, so the
// loader waits for it (up to 5 minutes) on a thread of its own and installs the sites when it appears.
static const wchar_t* kSiteNote = L"modloader-installed.txt";
struct Copied { unsigned long long size; long long time; };

static long long FileTicks(const fs::path& p) {
    std::error_code e; return (long long)fs::last_write_time(p, e).time_since_epoch().count();
}
static bool Same(const fs::path& p, const Copied& c) {
    std::error_code e;
    return fs::is_regular_file(p, e) && fs::file_size(p, e) == c.size && FileTicks(p) == c.time;
}
static std::vector<fs::path> ProfileSites() {
    std::vector<fs::path> out;
    wchar_t* ad = nullptr; size_t n = 0;
    if (_wdupenv_s(&ad, &n, L"APPDATA") || !ad) return out;
    fs::path root = fs::path(ad) / L"Dirt Town";
    free(ad);
    std::error_code ec;
    for (auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory() && fs::is_directory(e.path() / "sites", ec)) out.push_back(e.path() / "sites");
    return out;
}
// the note: line 1 the mod's site folder, then "name<TAB>size<TAB>time" per file
static bool ReadNote(const fs::path& dir, fs::path& from, std::map<std::wstring, Copied>& files) {
    FILE* f = _wfopen((dir / kSiteNote).c_str(), L"rb");
    if (!f) return false;
    char line[2048]; bool first = true;
    while (fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (first) { from = fs::path(std::u8string(s.begin(), s.end())); first = false; continue; }
        size_t a = s.find('\t'), b = a == std::string::npos ? a : s.find('\t', a + 1);
        if (b == std::string::npos) continue;
        std::string nm = s.substr(0, a);
        files[fs::path(std::u8string(nm.begin(), nm.end())).wstring()] =
            { strtoull(s.c_str() + a + 1, nullptr, 10), strtoll(s.c_str() + b + 1, nullptr, 10) };
    }
    fclose(f);
    return !first;
}
static void WriteNote(const fs::path& dir, const fs::path& from, const std::map<std::wstring, Copied>& files) {
    std::error_code e;
    if (files.empty()) { fs::remove(dir / kSiteNote, e); return; }
    FILE* f = _wfopen((dir / kSiteNote).c_str(), L"wb");
    if (!f) return;
    fprintf(f, "%s\n", U8(from).c_str());
    for (auto& [nm, c] : files) fprintf(f, "%s\t%llu\t%lld\n", U8(fs::path(nm)).c_str(), c.size, c.time);
    fclose(f);
}

// a site the loader installed whose mod folder is gone: take the unchanged copies back out
static void RemoveOrphanSites(const std::vector<fs::path>& profiles) {
    std::error_code ec;
    for (auto& prof : profiles)
        for (auto& site : fs::directory_iterator(prof, ec)) {
            if (!site.is_directory()) continue;
            fs::path from; std::map<std::wstring, Copied> files;
            if (!ReadNote(site.path(), from, files)) continue;
            std::error_code e;
            if (fs::is_directory(from, e)) continue;                  // the mod is still installed
            int gone = 0, kept = 0;
            for (auto& [nm, c] : files) {
                fs::path p = site.path() / nm;
                if (Same(p, c) && fs::remove(p, e)) gone++; else if (fs::exists(p, e)) kept++;
            }
            fs::remove(site.path() / kSiteNote, e);
            bool empty = fs::is_empty(site.path(), e);
            if (empty) fs::remove(site.path(), e);
            Log("sites: %s uninstalled (its mod folder %s is gone): %d file(s) removed%s", U8(site.path()).c_str(),
                U8(from).c_str(), gone, kept ? ", files you changed were kept" : (empty ? ", folder removed" : ""));
        }
}

static void InstallSitesInto(const std::vector<fs::path>& profiles) {
    std::error_code ec;
    RemoveOrphanSites(profiles);
    for (auto& d : mods::Dirs()) {
        fs::path src = d / "sites";
        if (!fs::is_directory(src, ec)) continue;
        for (auto& site : fs::directory_iterator(src, ec)) {
            if (!site.is_directory()) continue;
            for (auto& prof : profiles) {
                fs::path dir = prof / site.path().filename();
                fs::path oldFrom; std::map<std::wstring, Copied> old, now;
                ReadNote(dir, oldFrom, old);
                for (auto& f : fs::directory_iterator(site.path(), ec)) {
                    if (!f.is_regular_file()) continue;
                    fs::path dst = dir / f.path().filename();
                    std::wstring nm = f.path().filename().wstring();
                    std::error_code e2;
                    bool have = fs::exists(dst, e2);
                    auto o = old.find(nm);
                    bool ours = have && o != old.end() && Same(dst, o->second);   // still the copy we made
                    if (have && FileTicks(dst) >= FileTicks(f.path())) {
                        if (ours || (fs::file_size(dst, e2) == fs::file_size(f.path(), e2) && FileTicks(dst) == FileTicks(f.path())))
                            now[nm] = { fs::file_size(dst, e2), FileTicks(dst) };  // up to date and ours
                        continue;                                                  // or the player's newer edit
                    }
                    fs::create_directories(dir, e2);
                    if (have && !ours) fs::copy_file(dst, fs::path(dst) += ".bak", fs::copy_options::overwrite_existing, e2);
                    e2.clear();
                    fs::copy_file(f.path(), dst, fs::copy_options::overwrite_existing, e2);
                    Log("sites: %s %s -> %s%s", have ? "updated" : "installed", U8(f.path().filename()).c_str(),
                        U8(dst).c_str(), e2 ? " (FAILED)" : "");
                    if (!e2) now[nm] = { fs::file_size(dst, e2), FileTicks(dst) };
                }
                if (fs::is_directory(dir, ec)) WriteNote(dir, site.path(), now);
            }
        }
    }
}

static DWORD WINAPI WaitForProfile(LPVOID) {
    for (int i = 0; i < 300; i++) {                                    // 5 minutes
        Sleep(1000);
        auto profiles = ProfileSites();
        if (profiles.empty()) continue;
        Sleep(500);                                                     // let the game finish making it
        Log("sites: player profile created, installing sites now");
        InstallSitesInto(profiles);
        return 0;
    }
    Log("sites: no player profile appeared; sites will be installed at the next start");
    return 0;
}

static void InstallSites() {
    auto profiles = ProfileSites();
    if (!profiles.empty()) { InstallSitesInto(profiles); return; }
    bool any = false; std::error_code ec;
    for (auto& d : mods::Dirs()) any = any || fs::is_directory(d / "sites", ec);
    if (!any) return;
    Log("sites: no player profile yet (first start of the game), waiting for it");
    if (HANDLE t = CreateThread(nullptr, 0, WaitForProfile, nullptr, 0, nullptr)) CloseHandle(t);
}

// ------------------------------------------------------------------ code mods
// A mod may ship code: every mods/<mod>/*.dll (the mod folder itself, not its subfolders) is loaded into
// the game at start. They load on a thread of their own, after the game's own DLLs are in.
//
// Hot reload (mod_configs\mod_loader.ini "hot reload = true", docs/HOT_RELOAD.md): each DLL is loaded from a copy in
// mods\.cache\hot, so the mod maker's build can overwrite the real file while the game runs. A watcher sees the new
// file, calls the old build's MLUnload export (if it has one), drops its event callbacks and Luau functions, frees it
// and loads the new build from a fresh copy. A build that used HookCall stays: its hooks cannot be taken out.
struct Plugin {
    fs::path src;
    fs::file_time_type stamp{};
    std::uintmax_t size = 0;
    HMODULE mod = nullptr;
    int gen = 0;
    bool pinned = false;                                  // HookCall: never reloaded
};
static std::vector<Plugin> g_plugins;

static bool Stamp(const fs::path& p, fs::file_time_type& t, std::uintmax_t& n) {
    std::error_code ec;
    t = fs::last_write_time(p, ec); if (ec) return false;
    n = fs::file_size(p, ec); return !ec;
}

static HMODULE LoadCopy(Plugin& pl) {
    std::error_code ec;
    fs::path dir = g_game / "mods" / ".cache" / "hot";
    fs::create_directories(dir, ec);
    fs::path stem = pl.src.stem();
    fs::path dst = dir / (stem.wstring() + L"." + std::to_wstring(++pl.gen) + L".dll");
    fs::remove(dst, ec);
    if (!fs::copy_file(pl.src, dst, fs::copy_options::overwrite_existing, ec)) {
        Log("hot reload: could not copy %s (%s)", U8(pl.src).c_str(), ec.message().c_str());
        return nullptr;
    }
    fs::path pdb = pl.src; pdb.replace_extension(".pdb");     // so a debugger still finds the symbols
    if (fs::is_regular_file(pdb, ec)) fs::copy_file(pdb, dst.parent_path() / (dst.stem().wstring() + L".pdb"), fs::copy_options::overwrite_existing, ec);
    return LoadLibraryW(dst.c_str());
}

static void CallUnload(HMODULE m) {
    using UnloadFn = void (*)(void);
    if (auto f = (UnloadFn)GetProcAddress(m, "MLUnload")) {
        __try { f(); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("hot reload: MLUnload faulted (%08lX)", GetExceptionCode()); }
    }
}

static void Reload(Plugin& pl) {
    std::string name = U8(pl.src.filename());
    std::string why;
    if (pl.pinned || !ml::DropModule(pl.mod, &why)) {
        if (!pl.pinned) Log("hot reload: %s not reloaded: %s. Restart the game to load the new build.", name.c_str(), why.c_str());
        pl.pinned = true;
        ml::Toast(("Restart to load the new " + name).c_str());
        return;
    }
    CallUnload(pl.mod);
    int fns = luau::Forget(pl.mod);
    if (fns) Log("hot reload: %s added %d Luau function%s: the old build stays loaded for the scripts already running "
                 "(new scripts get the new build's)", name.c_str(), fns, fns == 1 ? "" : "s");
    else FreeLibrary(pl.mod);
    pl.mod = LoadCopy(pl);
    if (pl.mod) { Log("hot reload: %s reloaded (build %d)", name.c_str(), pl.gen); ml::Toast(("Reloaded " + name).c_str()); }
    else { Log("hot reload: %s FAILED to load (error %lu)", name.c_str(), GetLastError()); ml::Toast(("Reload failed: " + name).c_str()); }
}

static DWORD WINAPI WatchPlugins(LPVOID) {
    for (;;) {
        Sleep(500);
        for (auto& pl : g_plugins) {
            fs::file_time_type t; std::uintmax_t n;
            if (!Stamp(pl.src, t, n) || (t == pl.stamp && n == pl.size)) continue;
            // the build may still be writing it: wait until it stands still for one look and opens for reading
            Sleep(300);
            fs::file_time_type t2; std::uintmax_t n2;
            if (!Stamp(pl.src, t2, n2) || t2 != t || n2 != n) continue;
            HANDLE h = CreateFileW(pl.src.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            CloseHandle(h);
            pl.stamp = t; pl.size = n;
            Reload(pl);
        }
    }
}

static DWORD WINAPI LoadPlugins(LPVOID) {
    std::error_code ec;
    std::vector<fs::path> dlls;
    for (auto& d : mods::Dirs()) {
        for (auto& f : fs::directory_iterator(d, ec))
            if (f.is_regular_file() && Lower(U8(f.path().extension())) == ".dll") dlls.push_back(f.path());
    }
    std::sort(dlls.begin(), dlls.end());
    std::string hv = Lower(cfg::Get("mod_loader", "hot reload"));
    bool hot = cfg::ModderMode() && (hv == "true" || hv == "1" || hv == "yes" || hv == "on");
    Log("modder mode %s", cfg::ModderMode() ? "on: the inspector and hot reload work (mod_loader.ini)" : "off");
    if (hot) {
        fs::path dir = g_game / "mods" / ".cache" / "hot";
        fs::remove_all(dir, ec);                          // last session's copies
        Log("hot reload is on: code mods load from copies in %s and reload when their DLL changes", U8(dir).c_str());
    }
    for (auto& p : dlls) {
        Plugin pl; pl.src = p;
        Stamp(p, pl.stamp, pl.size);
        HMODULE m = hot ? LoadCopy(pl) : LoadLibraryW(p.c_str());
        DWORD err = m ? 0 : GetLastError();
        std::lock_guard<std::mutex> lk(g_mx);
        if (m) Log("code mod loaded: %s", U8(p).c_str());
        else Log("code mod FAILED to load (error %lu): %s", err, U8(p).c_str());
        pl.mod = m;
        if (hot && m) g_plugins.push_back(pl);
    }
    if (hot && !g_plugins.empty()) if (HANDLE t = CreateThread(nullptr, 0, WatchPlugins, nullptr, 0, nullptr)) CloseHandle(t);
    return 0;
}

// the part of a game data path after its data folder (".../Dirt Town/data/props.toml" -> "props.toml")
static bool RelData(const std::string& p, std::string& rel) {
    std::string l = Lower(p);
    size_t i = l.rfind("/data/");
    if (i == std::string::npos) return false;
    rel = l.substr(i + 6);
    return !rel.empty();
}

// ------------------------------------------------------------------ the hook
struct GStr { const char* p; size_t n; union { char buf[16]; size_t cap; }; };   // libstdc++ std::string
using ReadFn = uintptr_t(__fastcall*)(const GStr*, void*);
static ReadFn g_orig;

static uintptr_t __fastcall HkRead(const GStr* path, void* out) {
    std::string p;
    if (path && path->p && path->n < 4096) p.assign(path->p, path->n);
    std::string rel;
    if (!p.empty() && RelData(p, rel)) {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_seen.insert(rel).second) Log("read %s", rel.c_str());
        auto it = g_over.find(rel);
        if (it != g_over.end()) {
            static thread_local std::string alt;
            alt = it->second;
            GStr s{};
            s.p = alt.c_str(); s.n = alt.size(); s.cap = alt.size();
            uintptr_t r = g_orig(&s, out);
            Log("override %s -> %s (%s)", rel.c_str(), alt.c_str(), (r & 0xff) ? "ok" : "FAILED, the game's copy is used");
            if (r & 0xff) return r;
        }
    }
    return g_orig(path, out);
}

static const uint8_t kSig[] = {
    0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x55,0x57,0x56,0x53,0x48,0x81,0xec,0x28,0x04,0x00,0x00,
    0x48,0x8d,0xbc,0x24,0x80,0x00,0x00,0x00,0x49,0x89,0xcc,0x48,0x8d,0x74,0x24,0x70,0x48,0x89,0xd3,
    0x48,0x89,0x7c,0x24,0x70,0xc6,0x84,0x24,0x80,0x00 };
static const size_t kStolen = 19;                          // the pushes and the sub rsp: position-free

static uint8_t* FindReader() {
    auto base = (uint8_t*)GetModuleHandleW(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* s = base + sec->VirtualAddress;
        size_t n = sec->Misc.VirtualSize;
        for (size_t j = 0; j + sizeof kSig <= n; j++)
            if (s[j] == kSig[0] && !memcmp(s + j, kSig, sizeof kSig)) return s + j;
    }
    return nullptr;
}

static void WriteAbsJmp(uint8_t* at, const void* to) {
    at[0] = 0xFF; at[1] = 0x25; *(uint32_t*)(at + 2) = 0; *(const void**)(at + 6) = to;
}

static bool Install() {
    uint8_t* fn = FindReader();
    if (!fn) { Log("the game's file reader was not found: this build of the game is not supported, no overrides"); return false; }
    auto tramp = (uint8_t*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return false;
    memcpy(tramp, fn, kStolen);
    WriteAbsJmp(tramp + kStolen, fn + kStolen);
    g_orig = (ReadFn)tramp;
    DWORD old;
    VirtualProtect(fn, kStolen, PAGE_EXECUTE_READWRITE, &old);
    WriteAbsJmp(fn, (void*)&HkRead);
    for (size_t i = 14; i < kStolen; i++) fn[i] = 0x90;
    VirtualProtect(fn, kStolen, old, &old);
    FlushInstructionCache(GetCurrentProcess(), fn, kStolen);
    ml::LoaderWrote(fn, kStolen);
    Log("file reader hooked at dirttown.exe+0x%llx", (unsigned long long)(fn - (uint8_t*)GetModuleHandleW(nullptr)));
    return true;
}

// ------------------------------------------------------------------ crash note
// When the game crashes, the log gets one line with what crashed and in which file, so a "game will not
// start" report with modloader.log says whether a mod, the loader or the game itself fell over.
// The game's own handler (if it has one) still runs after.
static LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter;
static LONG WINAPI CrashNote(EXCEPTION_POINTERS* ep) {
    static volatile LONG once = 0;
    if (ep && ep->ExceptionRecord && InterlockedExchange(&once, 1) == 0 && g_log) {
        const EXCEPTION_RECORD* r = ep->ExceptionRecord;
        char mod[MAX_PATH] = "?"; uintptr_t off = (uintptr_t)r->ExceptionAddress;
        HMODULE hm = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)r->ExceptionAddress, &hm) && hm) {
            char full[MAX_PATH]; DWORD k = GetModuleFileNameA(hm, full, MAX_PATH);
            if (k && k < MAX_PATH) { const char* b = strrchr(full, '\\'); snprintf(mod, sizeof mod, "%s", b ? b + 1 : full); }
            off -= (uintptr_t)hm;
        }
        fprintf(g_log, "CRASH: exception 0x%08lX at %s+0x%llx (loader %s)", (unsigned long)r->ExceptionCode, mod,
                (unsigned long long)off, LOADER_VERSION);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
            fprintf(g_log, ", %s address 0x%llx", r->ExceptionInformation[0] == 1 ? "writing" : "reading",
                    (unsigned long long)r->ExceptionInformation[1]);
        fputs("\nCRASH: send this file (mods\\modloader.log) with the report\n", g_log);
        fflush(g_log);
    }
    return g_prevFilter ? g_prevFilter(ep) : EXCEPTION_CONTINUE_SEARCH;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_DETACH) { mods::TrialPassed(); return TRUE; }   // a clean exit: mods on trial passed
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    g_self = h;
    LoadReal();
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_game = fs::path(exe).parent_path();
    std::error_code ec;
    fs::create_directories(g_game / "mods", ec);
    g_log = _wfopen((g_game / "mods" / "modloader.log").c_str(), L"w");
    Log("Dirt Town Mod Loader %.*s, game folder %s", (int)strcspn(MyVersion(), ";"), MyVersion(), U8(g_game).c_str());
    g_prevFilter = SetUnhandledExceptionFilter(CrashNote);
    mods::Prepare(g_game, LOADER_VERSION, Log);          // mod folders and zips (unpacked once), turned-off ones out
    mods::Report(UpdateSelf());
    ml::Init((uint8_t*)GetModuleHandleW(nullptr), Log);   // what code mods get (sdk/modloader.h)
    ScanMods();
    kit::LoadMods(g_game, g_over, Log);                   // also each mod.toml's events and [[setting]] list
    cfg::Init(g_game.c_str(), Log);                       // <game>\mod_configs\*.ini: the loader's and each mod's settings
    InstallSites();
    if (!g_over.empty()) Install();
    else Log("no overrides found, nothing hooked");
    kit::PatchGame(Log);
    if (HANDLE t = CreateThread(nullptr, 0, LoadPlugins, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
