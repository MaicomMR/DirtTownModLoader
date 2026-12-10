// Where mods are (mod_dirs.h): mod folders and zipped mods in <game>\mods, as one list.
//
// A zip is unpacked once to mods\.unpacked\<zip name>\ and used from there like a folder; mods\.unpacked\<zip>.stamp
// remembers the zip's size and time, so it is unpacked again only when the zip changes, and its folder goes when
// the zip goes. Which folders inside a zip are mods: each folder that holds a mod.toml, an override\, sites\ or
// loader\ folder, or a .dll (not a version.dll), and is not inside another one. So all of these work:
//   MyTruck.zip: mod.toml, machines\...                      (the mod itself, named after the zip)
//   MyTruck.zip: my_truck\mod.toml, ...                      (one folder: named after it)
//   MyTruck.zip: version.dll, mods\my_truck\mod.toml, ...    (a zip made to unpack into the game folder)
// A folder mods\<name> beats a zip with a mod of the same name (the player unpacked it and kept the zip).
#include "mod_dirs.h"
#include "inflate.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

namespace fs = std::filesystem;

namespace mods {
namespace {
void NoLog(const char*, ...) {}
LogFn Log = NoLog;
fs::path g_game, g_cache;
std::vector<fs::path> g_dirs;
int g_mine = 0;
std::string g_mineText;
struct Late { std::string name; int need; std::string text; };
std::vector<Late> g_late;                                 // mods that need a newer loader
std::vector<std::string> g_foreign;                       // made for other loaders: "name: why"
std::vector<std::string> g_broken;                        // zips that could not be used: "name: why"
std::vector<std::string> g_trialNames;                    // loaded on trial: made for other game versions
std::vector<std::string> g_wrongGame;                     // made for other game versions: "name (made for ...)"
std::string g_gameId, g_gameNum, g_branch, g_build;

std::string U8(const fs::path& p) { auto u = p.generic_u8string(); return std::string(u.begin(), u.end()); }
std::string Lower(std::string s) { for (auto& c : s) { c = (char)tolower((unsigned char)c); if (c == '\\') c = '/'; } return s; }
std::wstring Wide(const std::string& s, UINT cp = CP_UTF8) {
    int n = MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
int g_handed = 0;                                          // mods whose machines the game loads itself (official\)
bool Parked(const fs::path& p) { auto n = p.filename().wstring(); return n.empty() || n[0] == L'.' || n[0] == L'_'; }
bool Ends(const std::string& s, const char* e) { size_t n = strlen(e); return s.size() >= n && !s.compare(s.size() - n, n, e); }

// a key of a mod.toml before its first [table]: its value without quotes
bool TopKey(const fs::path& toml, const char* key, std::string& val) {
    FILE* f = _wfopen(toml.c_str(), L"rb");
    if (!f) return false;
    char line[1024]; bool found = false; size_t kl = strlen(key), no = 0;
    while (!found && fgets(line, sizeof line, f)) {
        char* s = line;
        if (no++ == 0 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) s += 3;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == '[') break;
        if (strncmp(s, key, kl)) continue;
        char* q = s + kl;
        while (*q == ' ' || *q == '\t') q++;
        if (*q++ != '=') continue;
        while (*q == ' ' || *q == '\t') q++;
        std::string v;
        if (*q == '"' || *q == '\'') { char e = *q++; while (*q && *q != e && *q != '\n') v += *q++; }
        else while (*q && !isspace((unsigned char)*q) && *q != '#') v += *q++;
        val = v; found = true;
    }
    fclose(f);
    return found;
}

// ------------------------------------------------------------------ zip (PKWARE APPNOTE: stored and Deflate, zip64)
uint16_t R16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t R32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }
uint64_t R64(const uint8_t* p) { return uint64_t(R32(p)) | uint64_t(R32(p + 4)) << 32; }

uint32_t Crc32(const std::string& d) {
    static uint32_t t[256]; static bool made = false;
    if (!made) {
        for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
        made = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : d) c = t[(c ^ b) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

struct ZEntry { std::string name; uint16_t flags = 0, method = 0, time = 0, date = 0; uint32_t crc = 0; uint64_t csize = 0, usize = 0, local = 0; };

struct Zip {
    FILE* f = nullptr;
    std::vector<ZEntry> e;
    std::string err;
    ~Zip() { if (f) fclose(f); }
    bool Open(const fs::path& p) {
        f = _wfopen(p.c_str(), L"rb");
        if (!f) { err = "it cannot be opened"; return false; }
        _fseeki64(f, 0, SEEK_END);
        long long size = _ftelli64(f);
        if (size < 22) { err = "it is not a zip"; return false; }
        long long tail = std::min<long long>(size, 65557);
        std::vector<uint8_t> b((size_t)tail);
        if (_fseeki64(f, size - tail, SEEK_SET) || fread(b.data(), 1, b.size(), f) != b.size()) { err = "it cannot be read"; return false; }
        long long eocd = -1;
        for (long long i = tail - 22; i >= 0; i--) if (R32(&b[(size_t)i]) == 0x06054b50) { eocd = i; break; }
        if (eocd < 0) { err = "it is not a zip (or it is cut short)"; return false; }
        const uint8_t* ed = &b[(size_t)eocd];
        uint64_t count = R16(ed + 10), cdSize = R32(ed + 12), cdOff = R32(ed + 16);
        if (count == 0xFFFF || cdSize == 0xFFFFFFFF || cdOff == 0xFFFFFFFF) {          // zip64
            uint8_t r[56];
            if (eocd < 20 || R32(ed - 20) != 0x07064b50) { err = "a zip64 without its locator"; return false; }
            if (_fseeki64(f, (long long)R64(ed - 20 + 8), SEEK_SET) || fread(r, 1, 56, f) != 56 || R32(r) != 0x06064b50) { err = "a broken zip64 record"; return false; }
            count = R64(r + 32); cdSize = R64(r + 40); cdOff = R64(r + 48);
        }
        if (cdOff + cdSize > (uint64_t)size || cdSize > (256ull << 20)) { err = "its list of files is broken"; return false; }
        std::vector<uint8_t> cd((size_t)cdSize);
        if (cdSize && (_fseeki64(f, (long long)cdOff, SEEK_SET) || fread(cd.data(), 1, cd.size(), f) != cd.size())) { err = "it cannot be read"; return false; }
        size_t q = 0;
        for (uint64_t i = 0; i < count; i++) {
            if (q + 46 > cd.size() || R32(&cd[q]) != 0x02014b50) { err = "its list of files is broken"; return false; }
            ZEntry z;
            z.flags = R16(&cd[q + 8]); z.method = R16(&cd[q + 10]); z.time = R16(&cd[q + 12]); z.date = R16(&cd[q + 14]);
            z.crc = R32(&cd[q + 16]); z.csize = R32(&cd[q + 20]); z.usize = R32(&cd[q + 24]); z.local = R32(&cd[q + 42]);
            size_t nl = R16(&cd[q + 28]), xl = R16(&cd[q + 30]), cl = R16(&cd[q + 32]);
            if (q + 46 + nl + xl + cl > cd.size()) { err = "its list of files is broken"; return false; }
            z.name.assign((const char*)&cd[q + 46], nl);
            for (size_t x = q + 46 + nl, xe = x + xl; x + 4 <= xe;) {                   // zip64 sizes
                size_t id = R16(&cd[x]), sz = R16(&cd[x + 2]), d = x + 4, k = d;
                if (d + sz > xe) break;
                if (id == 1) {
                    if (z.usize == 0xFFFFFFFF && k + 8 <= d + sz) { z.usize = R64(&cd[k]); k += 8; }
                    if (z.csize == 0xFFFFFFFF && k + 8 <= d + sz) { z.csize = R64(&cd[k]); k += 8; }
                    if (z.local == 0xFFFFFFFF && k + 8 <= d + sz) { z.local = R64(&cd[k]); k += 8; }
                }
                x = d + sz;
            }
            for (auto& c : z.name) if (c == '\\') c = '/';
            e.push_back(std::move(z));
            q += 46 + nl + xl + cl;
        }
        return true;
    }
    bool Read(const ZEntry& z, std::string& out, std::string& why) {
        if (z.flags & 1) { why = "it is password protected"; return false; }
        if (z.method != 0 && z.method != 8) { why = "it is packed with method " + std::to_string(z.method) + " (zip it again as a normal zip)"; return false; }
        if (z.usize > (1ull << 31) || z.csize > (1ull << 31)) { why = "it is too big"; return false; }
        uint8_t h[30];
        if (_fseeki64(f, (long long)z.local, SEEK_SET) || fread(h, 1, 30, f) != 30 || R32(h) != 0x04034b50) { why = "its header is broken"; return false; }
        if (_fseeki64(f, (long long)z.local + 30 + R16(h + 26) + R16(h + 28), SEEK_SET)) { why = "it cannot be read"; return false; }
        std::vector<uint8_t> b((size_t)z.csize);
        if (!b.empty() && fread(b.data(), 1, b.size(), f) != b.size()) { why = "it is cut short"; return false; }
        if (z.method == 0) out.assign((const char*)b.data(), b.size());
        else {
            dtz::Inflate in; in.in = b.data(); in.n = b.size(); in.out.reserve((size_t)z.usize);
            if (!in.Run()) { why = "it does not unpack"; return false; }
            out = std::move(in.out);
        }
        if (out.size() != z.usize || Crc32(out) != z.crc) { why = "it is damaged (size or checksum)"; return false; }
        return true;
    }
};

// a path inside a zip that stays inside the folder it is unpacked to
bool SafeName(const std::string& n) {
    if (n.empty() || n[0] == '/' || n.find(':') != std::string::npos) return false;
    for (unsigned char c : n) if (c < 0x20) return false;
    for (size_t a = 0; a < n.size();) {
        size_t b = n.find('/', a); if (b == std::string::npos) b = n.size();
        std::string part = n.substr(a, b - a);
        if (part == "." || part == ".." || (part.empty() && b != n.size())) return false;
        a = b + 1;
    }
    return true;
}

// the folders of a zip that are mods ("" = the zip itself), lower case, with their '/'
std::vector<std::string> Roots(const std::vector<ZEntry>& es) {
    std::set<std::string> c;
    for (auto& z : es) {
        std::string l = Lower(z.name);
        if (!SafeName(l)) continue;
        size_t sl = l.rfind('/');
        std::string dir = sl == std::string::npos ? "" : l.substr(0, sl + 1), file = l.substr(dir.size());
        if (file == "mod.toml" || (Ends(file, ".dll") && file != "version.dll")) c.insert(dir);
        for (const char* sub : { "override/", "sites/", "loader/" }) {
            size_t at = l.find(sub);
            while (at != std::string::npos && at && l[at - 1] != '/') at = l.find(sub, at + 1);
            if (at != std::string::npos) c.insert(l.substr(0, at));
        }
    }
    std::vector<std::string> out;
    for (auto& r : c) {
        bool inner = false;
        for (auto& o : c) if (o.size() < r.size() && !r.compare(0, o.size(), o)) { inner = true; break; }
        if (!inner) out.push_back(r);
    }
    return out;
}

fs::path ZipPath(const std::string& name, bool utf8) {
    return fs::path(Wide(name, utf8 ? CP_UTF8 : 437));     // names without the UTF-8 flag are DOS code page 437
}

void SetTime(const fs::path& p, uint16_t time, uint16_t date) {
    SYSTEMTIME st{};
    st.wYear = WORD(1980 + (date >> 9)); st.wMonth = WORD((date >> 5) & 15); st.wDay = WORD(date & 31);
    st.wHour = WORD(time >> 11); st.wMinute = WORD((time >> 5) & 63); st.wSecond = WORD((time & 31) * 2);
    FILETIME lt, ft;
    if (!SystemTimeToFileTime(&st, &lt) || !LocalFileTimeToFileTime(&lt, &ft)) return;
    HANDLE h = CreateFileW(p.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

std::string Stamp(const fs::path& zip) {
    std::error_code ec;
    return std::to_string(fs::file_size(zip, ec)) + " " + std::to_string((long long)fs::last_write_time(zip, ec).time_since_epoch().count()) + " 1";
}

// the zip's mods as folders in the cache (unpacked now when it changed): original-case root paths
bool Unpack(const fs::path& zip, std::vector<fs::path>& roots) {
    std::error_code ec;
    std::wstring stem = zip.stem().wstring();
    fs::path dir = g_cache / stem, stampFile = g_cache / (stem + L".stamp");
    const std::string stamp = Stamp(zip), zn = U8(zip.filename());
    // unchanged since it was unpacked: the stamp lists its roots
    if (FILE* f = _wfopen(stampFile.c_str(), L"rb")) {
        char line[2048]; std::vector<fs::path> r; bool same = false, first = true;
        while (fgets(line, sizeof line, f)) {
            std::string s = line;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (first) { same = s == stamp; first = false; continue; }
            if (!s.empty() && s[0] == '/') r.push_back(dir / ZipPath(s.substr(1), true));
        }
        fclose(f);
        if (same && fs::is_directory(dir, ec)) { roots = r; return true; }
    }
    fs::remove_all(dir, ec);
    fs::remove(stampFile, ec);

    Zip z;
    if (!z.Open(zip)) { Log("mods: %s not used: %s", zn.c_str(), z.err.c_str()); g_broken.push_back(zn + ": " + z.err); return false; }
    std::vector<std::string> lr = Roots(z.e);
    if (lr.empty()) {
        Log("mods: %s holds no mod this loader reads (no mod.toml, override\\, sites\\ or .dll in it)", zn.c_str());
        g_foreign.push_back(zn + ": no mod this loader reads in it (made for another loader?)");
        return false;
    }
    fs::path part = g_cache / (stem + L".unpacking~");
    fs::remove_all(part, ec);
    fs::create_directories(part, ec);
    std::map<std::string, std::string> cased;              // lower root -> as written in the zip
    int n = 0, bad = 0;
    for (auto& e : z.e) {
        std::string l = Lower(e.name);
        const std::string* root = nullptr;
        for (auto& r : lr) if (!l.compare(0, r.size(), r)) { root = &r; break; }
        if (!root) continue;                                // outside every mod (a version.dll, a readme)
        if (!cased.count(*root)) cased[*root] = e.name.substr(0, root->size());
        if (!SafeName(l)) { Log("mods: %s: %s skipped (a path that leaves its folder)", zn.c_str(), e.name.c_str()); bad++; continue; }
        if (Ends(l, "/")) continue;                         // a folder
        std::string data, why;
        if (!z.Read(e, data, why)) { Log("mods: %s: %s not unpacked: %s", zn.c_str(), e.name.c_str(), why.c_str()); bad++; continue; }
        fs::path out = part / ZipPath(e.name, e.flags & 0x800);
        fs::create_directories(out.parent_path(), ec);
        FILE* f = _wfopen(out.c_str(), L"wb");
        if (!f) { Log("mods: %s: %s cannot be written to %s", zn.c_str(), e.name.c_str(), U8(out).c_str()); bad++; continue; }
        bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
        fclose(f);
        if (!ok) { Log("mods: %s: %s not written (disk full?)", zn.c_str(), e.name.c_str()); bad++; continue; }
        SetTime(out, e.time, e.date);
        n++;
    }
    if (bad) { fs::remove_all(part, ec); Log("mods: %s not used: %d file(s) in it could not be unpacked (see above)", zn.c_str(), bad); g_broken.push_back(zn + ": " + std::to_string(bad) + " file(s) in it could not be unpacked"); return false; }
    fs::rename(part, dir, ec);
    if (ec) { Log("mods: %s: the unpacked copy could not be moved into place (%s)", zn.c_str(), ec.message().c_str()); fs::remove_all(part, ec); return false; }
    std::string list;
    if (FILE* f = _wfopen(stampFile.c_str(), L"wb")) {
        fprintf(f, "%s\n", stamp.c_str());
        for (auto& r : lr) {
            fprintf(f, "/%s\n", U8(ZipPath(cased[r], true)).c_str());
            roots.push_back(dir / ZipPath(cased[r], true));
        }
        fclose(f);
    }
    Log("mods: %s unpacked to %s (%d files)", zn.c_str(), U8(dir).c_str(), n);
    return true;
}

// ------------------------------------------------------------------ notices
std::mutex g_nmx;
std::vector<std::string> g_queue;
bool g_showing = false;
DWORD WINAPI ShowNotices(LPVOID) {
    for (;;) {
        std::string t;
        {
            std::lock_guard<std::mutex> lk(g_nmx);
            if (g_queue.empty()) { g_showing = false; return 0; }
            t = g_queue.front(); g_queue.erase(g_queue.begin());
        }
        MessageBoxW(nullptr, Wide(t).c_str(), L"Dirt Town Mod Loader", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    }
}
}  // namespace

int VersionKey(const char* v) {
    int a = 0, b = 0, c = 0; sscanf(v, "%d.%d.%d", &a, &b, &c);
    return a * 10000 + b * 100 + c;
}

void Notice(const std::string& key0, const std::string& text) {
    std::string key = key0;
    for (auto& c : key) if (c == '\n' || c == '\r') c = ' ';
    std::lock_guard<std::mutex> lk(g_nmx);
    fs::path mark = g_game / "mods" / "modloader_notices.txt";
    if (FILE* f = _wfopen(mark.c_str(), L"rb")) {
        char line[4096]; bool seen = false;
        while (!seen && fgets(line, sizeof line, f)) {
            std::string s = line;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            seen = s == key;
        }
        fclose(f);
        if (seen) { Log("notice shown before (%s): not again", key.c_str()); return; }
    }
    if (FILE* f = _wfopen(mark.c_str(), L"ab")) { fprintf(f, "%s\n", key.c_str()); fclose(f); }
    Log("notice for the player: %s", text.c_str());
    g_queue.push_back(text + "\n\nThis message shows once (mods\\modloader.log has the details).");
    if (!g_showing) {
        if (HANDLE h = CreateThread(nullptr, 0, ShowNotices, nullptr, 0, nullptr)) { CloseHandle(h); g_showing = true; }
    }
}

// ------------------------------------------------------------------ which game this is
namespace {
bool Hex(const char* s, size_t n) {
    for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return true;
}
bool Dotted(const char* s, size_t n) {                    // "0.1.0"
    int dots = 0;
    for (size_t i = 0; i < n; i++) { if (s[i] == '.') dots++; else if (s[i] < '0' || s[i] > '9') return false; }
    return n >= 3 && dots >= 1 && s[0] != '.' && s[n - 1] != '.';
}
// The game names its own build in its read-only data: a 12-digit hex id (its source's commit, "9b728dc85f75") next
// to its version ("0.1.0"), in several places (the menu's corner, --version, the crash report). The id is the
// 12-hex string that is there most often, and the version is the dotted number right beside one of them.
void ReadGameId() {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    std::map<std::string, int> seen;
    std::map<std::string, std::string> beside;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if ((sec->Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_WRITE)) || !(sec->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA)) continue;
        const char* s = (const char*)base + sec->VirtualAddress;
        size_t n = sec->Misc.VirtualSize;
        if (sec->SizeOfRawData < n) n = sec->SizeOfRawData;
        for (size_t j = 1; j + 13 < n; j++) {
            if (s[j - 1] != 0 || s[j + 12] != 0 || !Hex(s + j, 12)) continue;
            std::string id(s + j, 12);
            seen[id]++;
            size_t a = j + 13, e = a;                     // the string after it, then the one before it
            while (e < n && s[e] && e - a < 16) e++;
            if (e < n && !s[e] && Dotted(s + a, e - a)) beside[id] = std::string(s + a, e - a);
            if (j >= 2) {
                size_t b = j - 2;
                while (b > 0 && s[b - 1] && j - 1 - b < 16) b--;
                if (Dotted(s + b, j - 1 - b) && !beside.count(id)) beside[id] = std::string(s + b, j - 1 - b);
            }
        }
    }
    int best = 1;
    for (auto& [id, c] : seen) if (c > best || (c == best && !g_gameId.empty() && beside.count(id) && !beside.count(g_gameId))) { best = c; g_gameId = id; }
    if (!g_gameId.empty() && beside.count(g_gameId)) g_gameNum = beside[g_gameId];
}
// steamapps\appmanifest_<app>.acf two folders up from the game: the branch the player picked (UserConfig BetaKey;
// no key = public) and the Steam build id installed
void ReadSteam(const fs::path& game) {
    fs::path acf = game.parent_path().parent_path() / "appmanifest_5275590.acf";
    FILE* f = _wfopen(acf.c_str(), L"rb");
    if (!f) return;
    std::string t; char b[4096]; size_t r;
    while ((r = fread(b, 1, sizeof b, f)) > 0) t.append(b, r);
    fclose(f);
    auto val = [&](size_t from, size_t to, const char* key) -> std::string {
        std::string k = std::string("\"") + key + "\"";
        size_t i = t.find(k, from);
        if (i == std::string::npos || i >= to) return "";
        size_t a = t.find('"', i + k.size()); if (a == std::string::npos) return "";
        size_t e = t.find('"', a + 1); if (e == std::string::npos) return "";
        return t.substr(a + 1, e - a - 1);
    };
    g_build = val(0, t.size(), "buildid");
    for (const char* blk : { "UserConfig", "MountedConfig" }) {
        size_t i = t.find(std::string("\"") + blk + "\"");
        if (i == std::string::npos) continue;
        size_t e = t.find('}', i);
        g_branch = val(i, e == std::string::npos ? t.size() : e, "BetaKey");
        if (g_branch.empty()) g_branch = "public";
        break;
    }
}
// game = ["9b728dc85f75", ...] (or one string) in a mod.toml: the game ids it is made for; empty: any
std::vector<std::string> GameList(const fs::path& toml) {
    std::vector<std::string> out;
    std::string v;
    if (!TopKey(toml, "game", v)) return out;
    FILE* f = _wfopen(toml.c_str(), L"rb");            // TopKey stops at the first space: read the whole line
    if (!f) return out;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char* s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == '[') break;
        if (strncmp(s, "game", 4) || (s[4] != ' ' && s[4] != '\t' && s[4] != '=')) continue;
        std::string l = s + 4;
        size_t eq = l.find('='); if (eq == std::string::npos) continue;
        bool q = false; std::string cur;
        for (size_t i = eq + 1; i < l.size(); i++) {
            char c = l[i];
            if (c == '"' || c == '\'') { if (q && !cur.empty()) out.push_back(Lower(cur)); cur.clear(); q = !q; continue; }
            if (!q && c == '#') break;
            if (q) cur += c;
        }
        break;
    }
    fclose(f);
    return out;
}
// ---- mods made for another game build: loaded on trial (2.4.0)
// A mod.toml's game = [...] that does not name this build no longer keeps a mod out: most mods still work after a
// game update. The mod is loaded "on trial": its name goes in mods\.cache\trial.txt while the game runs. If the
// game then crashes in its first 10 minutes (before a clean exit), the next start turns those mods off
// for this build (mods\.data\loader_turned_off.txt) and tells the player once. A new version of the mod (its mod.toml
// changes) gets a new trial. mod_loader.ini "strict game versions = true" keeps the old way: not loaded at all.
std::set<std::string> g_trial;                             // this start's mods on trial (low names)
std::map<std::string, std::string> g_off;                  // low name -> "game|stamp" turned off after a crash
std::vector<std::string> g_turnedOff;                      // turned off this start, for the notice
fs::path TrialFile() { return g_game / "mods" / ".data" / "loader_trial.txt"; }
fs::path OffFile() { return g_game / "mods" / ".data" / "loader_turned_off.txt"; }
std::string TrialStamp(const fs::path& toml) {
    std::error_code ec;
    auto t = fs::last_write_time(toml, ec);
    return std::to_string(ec ? 0 : (long long)t.time_since_epoch().count()) + "-" + std::to_string(ec ? 0 : (long long)fs::file_size(toml, ec));
}
bool Strict() {
    std::ifstream f(g_game / "mod_configs" / "mod_loader.ini");
    std::string l;
    while (std::getline(f, l)) {
        std::string t = Lower(l);
        if (t.rfind("strict game versions", 0) == 0) { auto e = t.find('='); if (e != std::string::npos) return t.find("true", e) != std::string::npos; }
    }
    return false;
}
void TrialStart() {
    std::error_code ec;
    fs::create_directories(g_game / "mods" / ".data", ec);
    { std::ifstream f(OffFile()); std::string l; while (std::getline(f, l)) { auto a = l.find('|'); if (a != std::string::npos) g_off[l.substr(0, a)] = l.substr(a + 1); } }
    std::ifstream f(TrialFile());
    std::string l, game; bool any = false;
    if (std::getline(f, game)) while (std::getline(f, l)) {
        auto a = l.find('|'); if (a == std::string::npos) continue;
        if (game != g_gameId) continue;                    // the game updated since: everyone gets a new trial
        g_off[l.substr(0, a)] = game + "|" + l.substr(a + 1);
        g_turnedOff.push_back(l.substr(0, a)); any = true;
        Log("mod %s: on trial for game %s and the game stopped without a clean exit: turned off for this game build", l.substr(0, a).c_str(), game.c_str());
    }
    f.close();
    fs::remove(TrialFile(), ec);
    if (any) { std::ofstream o(OffFile()); for (auto& [k, v] : g_off) o << k << "|" << v << "\n"; }
}
// true: load it on trial; false: turned off after a crash (the same mod.toml on this game)
bool TrialAdmit(const std::string& low, const fs::path& toml) {
    auto it = g_off.find(low);
    std::string want = g_gameId + "|" + TrialStamp(toml);
    if (it != g_off.end() && it->second == want) return false;
    g_trial.insert(low + "|" + TrialStamp(toml));
    return true;
}
void TrialWrite() {
    if (g_trial.empty()) return;
    std::ofstream o(TrialFile());
    o << g_gameId << "\n";
    for (auto& t : g_trial) o << t << "\n";
}
bool GameFits(const std::vector<std::string>& list) {
    if (list.empty() || g_gameId.empty()) return true;    // not said, or the game's id not found: load it
    for (auto& g : list) {
        if (g == "any") return true;
        if (g.size() >= 7 && g.size() <= g_gameId.size() && !g_gameId.compare(0, g.size(), g)) return true;
    }
    return false;
}
}  // namespace

const std::string& GameId() { return g_gameId; }
void TrialPassed() {
    static bool done = false;
    if (done) return;
    done = true;
    std::error_code ec;
    if (fs::remove(TrialFile(), ec)) Log("mods on trial: the game ran 10 minutes, they passed for this start");
}
const std::string& GameNumber() { return g_gameNum; }
const std::string& SteamBranch() { return g_branch; }
const std::string& SteamBuild() { return g_build; }


namespace {
// ---- the game's own mods (game builds since d688fe6ae923): %APPDATA%\Dirt Town\<Steam account>\mods\<folder>\mod.toml
// with format = 1. A mod of ours may carry its machines in that format too, in <mod>\official\<folder>\: on such a
// game that copy goes to the game's mods folder (each account's that has one) and the loader's own version of the mod
// is not loaded. The copies carry a .modloader file (the game ignores it): only those are updated or taken away.
bool g_gameMods = false;
int g_gameFormat = 0;                                     // the mod format the game reads (1 since d688, 2 since 48a77946f76f)
std::vector<std::string> g_official;                      // "folder (mod)" installed or up to date this start
std::vector<std::string> g_oldFormat;                     // "mod: folder (format N)" not copied: the game reads another format

// the bytes right after text in the game's read-only data ("" when it is not there)
std::string ImageAfter(const char* text, size_t n) {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    size_t k = strlen(text);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if ((sec->Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_WRITE)) || !(sec->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA)) continue;
        const char* s = (const char*)base + sec->VirtualAddress;
        size_t m = sec->Misc.VirtualSize < sec->SizeOfRawData ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        for (size_t j = 0; j + k + n <= m; j++) if (s[j] == text[0] && !memcmp(s + j, text, k)) return std::string(s + j + k, n);
    }
    return "";
}
// the game's own refusal line names the format it reads: "mod.toml: written for mod format %d, this game reads 2"
int ReadGameFormat() {
    std::string d = ImageAfter(", this game reads ", 2);
    if (d.empty() || d[0] < '1' || d[0] > '9') return 1;  // not found: the first builds with mods read format 1
    return (d.size() > 1 && d[1] >= '0' && d[1] <= '9') ? (d[0] - '0') * 10 + (d[1] - '0') : d[0] - '0';
}

bool ImageHas(const char* text) {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    size_t k = strlen(text);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if ((sec->Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_WRITE)) || !(sec->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA)) continue;
        const char* s = (const char*)base + sec->VirtualAddress;
        size_t n = sec->Misc.VirtualSize < sec->SizeOfRawData ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        for (size_t j = 0; j + k <= n; j++) if (s[j] == text[0] && !memcmp(s + j, text, k)) return true;
    }
    return false;
}
std::vector<fs::path> GameModDirs() {                     // every account's mods folder the game made
    std::vector<fs::path> out;
    wchar_t app[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH);
    if (!n || n >= MAX_PATH) return out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::path(app) / L"Dirt Town", ec)) {
        if (!e.is_directory(ec)) continue;
        if (fs::is_directory(e.path() / L"mods", ec)) { out.push_back(e.path() / L"mods"); continue; }
        // a Steam account's folder (all digits) without mods yet: make it, so mods work on the first start too
        std::wstring nm = e.path().filename().wstring();
        bool acct = !nm.empty();
        for (wchar_t c : nm) if (c < L'0' || c > L'9') acct = false;
        std::error_code e2;
        if (acct && fs::create_directory(e.path() / L"mods", e2)) {
            Log("game: made the game's mods folder %s", U8(e.path() / L"mods").c_str());
            out.push_back(e.path() / L"mods");
        }
    }
    return out;
}

// a folder in mods that is not a mod itself, but holds one deeper (unzipped one folder too deep):
// the outermost folders under it with a mod.toml, override\ or sites\ (official\ copies are skipped)
bool IsModDir(const fs::path& d) {
    std::error_code ec;
    if (fs::is_regular_file(d / "mod.toml", ec) || fs::is_directory(d / "override", ec) || fs::is_directory(d / "sites", ec)) return true;
    for (auto it = fs::directory_iterator(d, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::string f = Lower(U8(it->path().filename()));
        if (it->is_regular_file(ec) && Ends(f, ".dll") && f != "version.dll") return true;
    }
    return false;
}
void NestedMods(const fs::path& d, int depth, std::vector<fs::path>& out) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(d, ec)) {
        if (!e.is_directory(ec) || Parked(e.path()) || Lower(U8(e.path().filename())) == "official") continue;
        if (fs::is_regular_file(e.path() / "mod.toml", ec)) out.push_back(e.path());
        else if (depth > 1) NestedMods(e.path(), depth - 1, out);
    }
}
std::string Fingerprint(const fs::path& dir) {            // the files' names, sizes and times
    std::string f;
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto& e : fs::directory_iterator(dir, ec)) if (e.is_regular_file(ec)) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (auto& p : files) {
        auto t = fs::last_write_time(p, ec).time_since_epoch().count();
        f += U8(p.filename()) + " " + std::to_string(fs::file_size(p, ec)) + " " + std::to_string((long long)t) + "\n";
    }
    return f;
}
std::string ReadAll(const fs::path& p) {
    std::string d;
    if (FILE* f = _wfopen(p.c_str(), L"rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.append(b, n); fclose(f); }
    return d;
}
// the mod's official\<folder>\ copies into each game mods folder; true when it has any the game reads.
// A folder's mod.toml says its format; only folders of the format this game reads are copied, so a mod may carry
// one folder for each format (official\<id>_f1\, official\<id>_f2\, ...) and work on every build. A folder of
// another format is not copied (the game would refuse it), and a copy of it the loader made before is taken out.
bool InstallOfficial(const std::string& mod, const fs::path& dir, const std::vector<fs::path>& targets, std::set<std::wstring>& mine) {
    std::error_code ec;
    bool any = false;
    for (auto& e : fs::directory_iterator(dir / "official", ec)) {
        if (!e.is_directory(ec) || !fs::is_regular_file(e.path() / "mod.toml", ec)) continue;
        std::string fv;
        int fmt = TopKey(e.path() / "mod.toml", "format", fv) ? atoi(fv.c_str()) : 0;
        if (fmt != g_gameFormat) {
            Log("mod %s: official\\%s is written for the game's mod format %d, this game reads %d: not copied to the "
                "game's mods folder", mod.c_str(), U8(e.path().filename()).c_str(), fmt, g_gameFormat);
            g_oldFormat.push_back(mod + ": " + U8(e.path().filename()) + " (format " + std::to_string(fmt) + ")");
            continue;
        }
        any = true;
        std::string stamp = "made by the Dirt Town Mod Loader from " + U8(e.path()) + "\n" + Fingerprint(e.path());
        for (auto& t : targets) {
            fs::path dst = t / e.path().filename();
            mine.insert(Wide(Lower(U8(dst))));
            if (fs::exists(dst, ec)) {
                if (!fs::is_regular_file(dst / ".modloader", ec)) {
                    Log("mod %s: %s is in the game's mods folder already, not from the loader: left as it is", mod.c_str(), U8(dst).c_str());
                    continue;
                }
                if (ReadAll(dst / ".modloader") == stamp) continue;
                fs::remove_all(dst, ec);
            }
            fs::create_directories(dst, ec);
            bool ok = !ec;
            for (auto& f : fs::directory_iterator(e.path(), ec))
                if (f.is_regular_file(ec)) ok = fs::copy_file(f.path(), dst / f.path().filename(), fs::copy_options::overwrite_existing, ec) && ok;
            if (FILE* m = _wfopen((dst / ".modloader").c_str(), L"wb")) { fwrite(stamp.data(), 1, stamp.size(), m); fclose(m); }
            Log("mod %s: its machines in the game's own format -> %s%s", mod.c_str(), U8(dst).c_str(), ok ? "" : " (some files FAILED to copy)");
        }
        g_official.push_back(U8(e.path().filename()) + " (" + mod + ")");
    }
    return any;
}
}  // namespace

namespace {
// Since 0.2.0 the game has its own MODS button, and it shows its own mods folder (AppData\Roaming\Dirt Town\<id>\mods).
// Players put the loader's mods there too, where the game refuses them ("mod.toml: format is missing") and the
// loader never looks. A folder there that is a mod for this loader goes to <game>\mods before anything reads it.
// The game's own mods have format = ... in their mod.toml and are never touched, nor the loader's copies (.modloader).
std::vector<std::string> g_moved;                         // "name" moved to <game>\mods this start
std::vector<std::string> g_stuck;                         // "name: why" left in the game's mods folder
bool LoaderMod(const fs::path& d) {
    std::error_code ec;
    std::string v;
    if (fs::is_regular_file(d / "mod.toml", ec)) return !TopKey(d / "mod.toml", "format", v);
    if (IsModDir(d)) return true;                          // override\, sites\ or a code mod's .dll, no mod.toml
    std::vector<fs::path> in;
    NestedMods(d, 3, in);                                  // unzipped a folder too deep: only if all of them are ours
    if (in.empty()) return false;
    for (auto& m : in) if (TopKey(m / "mod.toml", "format", v)) return false;
    return true;
}
bool CopyTree(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec) return false;
    for (auto& e : fs::directory_iterator(from, ec)) {
        fs::path t = to / e.path().filename();
        if (e.is_directory(ec)) { if (!CopyTree(e.path(), t)) return false; }
        else if (!fs::copy_file(e.path(), t, fs::copy_options::overwrite_existing, ec)) return false;
    }
    return !ec;
}
void MoveFromGameFolders(const fs::path& root, const std::vector<fs::path>& gameMods) {
    std::error_code ec;
    for (auto& t : gameMods) {
        std::vector<fs::path> found;
        for (auto& e : fs::directory_iterator(t, ec))
            if (e.is_directory(ec) && !Parked(e.path()) && !fs::exists(e.path() / ".modloader", ec) && LoaderMod(e.path()))
                found.push_back(e.path());
        for (auto& from : found) {
            std::string nm = U8(from.filename()), here;
            { auto w = fs::path(t).make_preferred().u8string(); here.assign(w.begin(), w.end()); }
            fs::path to = root / from.filename();
            if (fs::exists(to, ec)) {
                Log("mods: %s is a mod for this loader in the game's own mods folder (%s), and mods\\%s is there too: that one "
                    "is used, this one left where it is", nm.c_str(), U8(t).c_str(), nm.c_str());
                g_stuck.push_back(nm + ": it is in mods too, that one is used (take this one out of " + here + ")");
                continue;
            }
            std::error_code e1, e2;
            fs::create_directories(root, e1);
            fs::rename(from, to, e1);                      // the same drive: one step
            if (e1) {                                      // another drive: copy, then take the old one away
                if (CopyTree(from, to)) fs::remove_all(from, e2);
                else { fs::remove_all(to, e2); e2 = std::make_error_code(std::errc::io_error); }
                if (fs::exists(from, e1) && !fs::exists(to, e1)) {
                    Log("mods: %s is a mod for this loader in the game's own mods folder (%s): moving it to mods FAILED, "
                        "move it there yourself", nm.c_str(), U8(t).c_str());
                    g_stuck.push_back(nm + ": could not be moved, move it from " + here + " to mods yourself");
                    continue;
                }
            }
            Log("mods: %s was in the game's own mods folder (%s), where the game refuses it and the loader does not look: "
                "moved to %s", nm.c_str(), U8(t).c_str(), U8(to).c_str());
            g_moved.push_back(nm);
        }
    }
}
}  // namespace

bool GameHasMods() { return g_gameMods; }
int GameModFormat() { return g_gameFormat; }
const std::vector<std::string>& OfficialCopies() { return g_official; }

void Prepare(const fs::path& game, const char* loaderVersion, LogFn log) {
    if (log) Log = log;
    g_game = game; g_cache = game / "mods" / ".unpacked";
    ReadGameId(); ReadSteam(game);
    Log("game: Dirt Town %s %s, Steam branch %s, Steam build %s", g_gameNum.empty() ? "?" : g_gameNum.c_str(),
        g_gameId.empty() ? "(its build id was not found)" : g_gameId.c_str(),
        g_branch.empty() ? "(not from Steam)" : g_branch.c_str(), g_build.empty() ? "?" : g_build.c_str());
    g_mineText = loaderVersion; g_mine = VersionKey(loaderVersion);
    g_gameMods = ImageHas("mod: loaded");
    g_gameFormat = g_gameMods ? ReadGameFormat() : 0;
    g_oldFormat.clear(); g_official.clear();
    std::vector<fs::path> gameMods = g_gameMods ? GameModDirs() : std::vector<fs::path>();
    std::set<std::wstring> mine;                           // the game mods folders' copies still wanted
    if (g_gameMods) Log("game: it has its own mods, format %d (%zu mods folder%s): mods with an official folder of that format go there",
                        g_gameFormat, gameMods.size(), gameMods.size() == 1 ? "" : "s");
    std::error_code ec;
    fs::path root = game / "mods";
    fs::remove(root / "modloader_branch.txt", ec);         // 1.8's notice marker (modloader_notices.txt now)
    g_moved.clear(); g_stuck.clear();
    MoveFromGameFolders(root, gameMods);

    TrialStart();
    bool strict = Strict();
    struct Mod { std::string name, low; fs::path dir; std::string zip; };
    std::vector<Mod> all;
    std::set<std::string> taken;
    std::vector<fs::path> zips;
    for (auto& e : fs::directory_iterator(root, ec)) {
        if (Parked(e.path())) continue;
        if (e.is_directory()) {
            std::string nm = U8(e.path().filename());
            std::vector<fs::path> inner;
            if (!IsModDir(e.path())) NestedMods(e.path(), 3, inner);
            if (inner.empty()) { all.push_back({ nm, Lower(nm), e.path(), "" }); taken.insert(Lower(nm)); continue; }
            for (auto& d : inner) {
                std::string in = U8(d.filename());
                if (taken.count(Lower(in))) { Log("mods: %s inside %s is also a folder in mods: that one is used", in.c_str(), nm.c_str()); continue; }
                Log("mods: %s is a folder in a folder (mods\\%s\\...\\%s): loaded from there", in.c_str(), nm.c_str(), in.c_str());
                all.push_back({ in, Lower(in), d, "" }); taken.insert(Lower(in));
            }
        } else if (e.is_regular_file() && Lower(U8(e.path().extension())) == ".zip") zips.push_back(e.path());
    }
    // the cache: what is there for zips that are gone (or parked) goes
    std::set<std::wstring> keep;
    for (auto& z : zips) keep.insert(z.stem().wstring());
    for (auto& e : fs::directory_iterator(g_cache, ec)) {
        std::wstring s = e.path().filename().wstring();
        if (Ends(Lower(U8(e.path().filename())), ".stamp")) s = e.path().stem().wstring();
        bool has = false;
        for (auto& k : keep) if (!_wcsicmp(k.c_str(), s.c_str())) has = true;
        if (has && !Ends(Lower(U8(e.path().filename())), ".unpacking~")) continue;
        std::error_code e2;
        fs::remove_all(e.path(), e2);
        Log("mods: %s removed from the unpacked copies (its zip is gone)", U8(e.path().filename()).c_str());
    }
    std::sort(zips.begin(), zips.end());
    if (!zips.empty()) fs::create_directories(g_cache, ec);
    for (auto& z : zips) {
        std::vector<fs::path> roots;
        if (!Unpack(z, roots)) continue;
        for (auto& r : roots) {
            std::string nm = r.filename().empty() ? U8(r.parent_path().filename()) : U8(r.filename());
            fs::path d = r.filename().empty() ? r.parent_path() : r;
            if (taken.count(Lower(nm))) {
                Log("mods: %s: %s is also a folder in mods (or another zip): that one is used, not the zip's", U8(z.filename()).c_str(), nm.c_str());
                continue;
            }
            taken.insert(Lower(nm));
            all.push_back({ nm, Lower(nm), d, U8(z.filename()) });
        }
    }
    std::sort(all.begin(), all.end(), [](const Mod& a, const Mod& b) { return a.low < b.low; });
    g_dirs.clear(); g_handed = 0;
    for (auto& m : all) {
        fs::path toml = m.dir / "mod.toml";
        std::string v, from = m.zip.empty() ? "" : " (from " + m.zip + ")";
        bool hasToml = fs::is_regular_file(toml, ec);
        if (hasToml && TopKey(toml, "enabled", v) && Lower(v) == "false") { Log("mod %s%s: enabled = false, not loaded", m.name.c_str(), from.c_str()); continue; }
        // official\<folder>\ goes to the game whether or not the mod has a mod.toml of its own beside it
        if (g_gameMods && fs::is_directory(m.dir / "official", ec)) {
            if (gameMods.empty())
                Log("mod %s%s: the game's mods folder is not there yet (the game makes it on its first start): start the game again", m.name.c_str(), from.c_str());
            if (InstallOfficial(m.name, m.dir, gameMods, mine)) {
                Log("mod %s%s: the game loads its machines itself; the loader's version of it is not loaded", m.name.c_str(), from.c_str());
                ++g_handed;
                continue;
            }
        }
        if (hasToml) {
            if (TopKey(toml, "loader", v) && VersionKey(v.c_str()) > g_mine) {
                Log("mod %s%s: needs loader %s or newer (this is %s), not loaded", m.name.c_str(), from.c_str(), v.c_str(), g_mineText.c_str());
                g_late.push_back({ m.name, VersionKey(v.c_str()), v });
                continue;
            }
            auto games = GameList(toml);
            if (!GameFits(games)) {
                std::string l;
                for (auto& g : games) l += (l.empty() ? "" : ", ") + g;
                if (strict) {
                    Log("mod %s%s: made for game %s, this is %s: not loaded (strict game versions)", m.name.c_str(), from.c_str(), l.c_str(), g_gameId.c_str());
                    g_wrongGame.push_back(m.name + " (made for " + l + ")");
                    continue;
                }
                if (!TrialAdmit(m.low, toml)) {
                    Log("mod %s%s: made for game %s and it stopped the game on this build: still off (a new version of the mod gets another try)", m.name.c_str(), from.c_str(), l.c_str());
                    continue;
                }
                Log("mod %s%s: made for game %s, this is %s: loaded on trial (turned off by itself if it stops the game)", m.name.c_str(), from.c_str(), l.c_str(), g_gameId.c_str());
                g_trialNames.push_back(m.name + " (made for " + l + ")");
            }
        }
        // made for other loaders: say so instead of failing quietly
        if (fs::exists(m.dir / "mod.dtenc", ec)) {
            g_foreign.push_back(m.name + ": a locked pack for the Dirt Town Launcher (it needs that launcher's own loader)");
            Log("mod %s%s: a locked .dtenc pack for another loader, not loaded", m.name.c_str(), from.c_str());
            continue;
        }
        if (fs::exists(m.dir / "mod.json", ec) && !fs::exists(toml, ec) && !fs::is_directory(m.dir / "override", ec))
            g_foreign.push_back(m.name + ": a plugin for another runtime (mod.json)");
        g_dirs.push_back(m.dir);
        Log("mod folder %s%s", U8(m.dir).c_str(), from.c_str());
    }
    TrialWrite();
    // copies the loader made for mods that are gone or turned off
    for (auto& t : gameMods)
        for (auto& e : fs::directory_iterator(t, ec)) {
            if (!e.is_directory(ec) || !fs::is_regular_file(e.path() / ".modloader", ec) || mine.count(Wide(Lower(U8(e.path()))))) continue;
            std::error_code e2;
            fs::remove_all(e.path(), e2);
            Log("mods: %s taken out of the game's mods folder (its mod is gone or turned off)", U8(e.path()).c_str());
        }
}

const std::vector<fs::path>& Dirs() { return g_dirs; }
const char* LoaderVersion() { return g_mineText.c_str(); }
int Count() {
    int n = g_handed;                                      // the mods handed to the game's own mods folder count too
    std::error_code ec;
    for (auto& d : g_dirs) {
        bool mod = fs::is_regular_file(d / "mod.toml", ec) || fs::is_directory(d / "override", ec) || fs::is_directory(d / "sites", ec);
        for (auto it = fs::directory_iterator(d, ec); !mod && !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::string f = Lower(U8(it->path().filename()));
            mod = it->is_regular_file(ec) && f.size() > 4 && f.compare(f.size() - 4, 4, ".dll") == 0 && f != "version.dll";
        }
        n += mod;
    }
    return n;
}

fs::path Dir(const std::string& name) {
    std::string l = Lower(name);
    for (auto& d : g_dirs) if (Lower(U8(d.filename())) == l) return d;
    return {};
}

std::string DirA(const char* name) {
    fs::path d = Dir(name);
    if (d.empty()) return "";
    std::wstring w = d.wstring();
    int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s + "\\";
}

void Report(int updatedTo) {
    std::error_code ec;
    if (fs::exists(g_game / "modloader_dt.exe", ec))
        g_foreign.push_back("modloader_dt.exe (another mod loader's launcher, next to dirttown.exe)");
    if (!g_foreign.empty()) {
        std::string t = "These are made for another mod loader, so this one does not load them:\n", key = "foreign";
        for (auto& f : g_foreign) { t += "\n  - " + f; key += "|" + f.substr(0, f.find(':')); }
        t += "\n\nOnly one mod loader can run at a time (each is a version.dll next to dirttown.exe). Mods made for this one "
             "are folders or zips in mods with a mod.toml.";
        Notice(key, t);
    }
    const char* where = "\n\nThe game's MODS button only lists mods in the game's own format. Mods for this loader go in the mods "
                        "folder next to dirttown.exe (Steam: right-click Dirt Town > Manage > Browse local files).";
    if (!g_moved.empty()) {
        std::string t = "These mods were in the game's own mods folder (AppData), where the game does not load them. They are "
                        "moved to the mods folder next to dirttown.exe now, and load from there:\n", key = "moved";
        for (auto& m : g_moved) { t += "\n  - " + m; key += "|" + m; }
        Notice(key, t + where);
    }
    if (!g_stuck.empty()) {
        std::string t = "These mods are in the game's own mods folder (AppData), where the game does not load them:\n", key = "stuck";
        for (auto& m : g_stuck) { t += "\n  - " + m; key += "|" + m.substr(0, m.find(':')); }
        Notice(key, t + where);
    }
    if (!g_broken.empty()) {
        std::string t = "These zips in mods could not be used:\n", key = "broken";
        for (auto& b : g_broken) { t += "\n  - " + b; key += "|" + b; }
        t += "\n\nDownload them again, or unzip them into mods yourself.";
        Notice(key, t);
    }
    if (!g_oldFormat.empty()) {
        std::string t = "These mods carry machines in an older format of the game's own mods. This game reads mod format " +
                        std::to_string(g_gameFormat) + ", so their machines are not copied to the game's mods folder and are "
                        "not at the station:\n", key = "format" + std::to_string(g_gameFormat);
        for (auto& o : g_oldFormat) { t += "\n  - " + o; key += "|" + o; }
        t += "\n\nWait for an update of the mod made for this version of Dirt Town.";
        Notice(key, t);
    }
    if (!g_trialNames.empty()) {
        std::string t = "These mods are made for another version of Dirt Town. They are loaded anyway, most mods still work "
                        "after a game update:\n", key = "trial:" + g_gameId;
        for (auto& w : g_trialNames) { t += "\n  - " + w; key += "|" + w; }
        t += "\n\nIf one of them stops the game, the loader turns it off by itself the next time and tells you. "
             "A new version of that mod gets another try.";
        Notice(key, t);
    }
    if (!g_turnedOff.empty()) {
        std::string t = "The game stopped while these mods, made for another version of Dirt Town, were on trial. They are "
                        "turned off for this version of the game:\n", key = "off:" + g_gameId;
        for (auto& w : g_turnedOff) { t += "\n  - " + w; key += "|" + w; }
        t += "\n\nWhen the mod gets an update it is tried again. To try the same version again, delete "
             "mods\\.data\\loader_turned_off.txt.";
        Notice(key, t);
    }
    if (!g_wrongGame.empty()) {
        std::string t = "These mods are made for another version of Dirt Town, so they are not loaded:\n", key = "game:" + g_gameId;
        for (auto& w : g_wrongGame) { t += "\n  - " + w; key += "|" + w; }
        t += "\n\nYour game is " + (g_gameNum.empty() ? std::string() : g_gameNum + " ") + g_gameId +
             (g_branch.empty() ? std::string() : " (Steam branch " + g_branch + ")") + ". Wait for an update of the mod, or if "
             "one of Dirt Town's Steam branches still has the version they are made for, switch to it: right-click Dirt Town > "
             "Properties > Betas.";
        Notice(key, t);
    }
    std::string now, later, key = "newer";
    for (auto& l : g_late) {
        (l.need <= updatedTo ? now : later) += "\n  - " + l.name + " (needs " + l.text + ")";
        key += "|" + l.name + "@" + l.text;
    }
    if (!now.empty())
        Notice(key + "|restart", "The mod loader updated itself just now. Close the game and start it again to load:\n" + now);
    if (!later.empty())
        Notice(key, "These mods need a newer Dirt Town Mod Loader than this one (" + g_mineText + "), so they are not loaded:\n" + later +
               "\n\nInstall the newest loader: its version.dll goes next to dirttown.exe.");
}

std::string Sha256File(const fs::path& p) {
    std::string hex;
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_HASH_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return hex;
    if (BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        if (FILE* f = _wfopen(p.c_str(), L"rb")) {
            std::vector<uint8_t> b(1 << 20); size_t n; bool ok = true;
            while (ok && (n = fread(b.data(), 1, b.size(), f)) > 0) ok = BCryptHashData(h, b.data(), (ULONG)n, 0) == 0;
            fclose(f);
            uint8_t d[32];
            if (ok && BCryptFinishHash(h, d, 32, 0) == 0) { char x[3]; for (auto c : d) { snprintf(x, sizeof x, "%02x", c); hex += x; } }
        }
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(a, 0);
    return hex;
}
}  // namespace mods
