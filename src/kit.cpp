// Kit mods: mods made for the Dirt Town Spawn Menu kit (Nexus 62), loaded without its installer.
//
// A kit mod is a folder with a mod.toml and the game files it adds under their game paths:
//
//     mods/example_heavy_dozer/mod.toml
//     mods/example_heavy_dozer/machines/dozer_heavy.toml      -> the game file machines/dozer_heavy.toml
//
// mod.toml (the kit's MODDING_GUIDE.txt): enabled, needs = [files], [[site_edit]] file + find/replace or
// append, [[catalog]] name/display/class/kind/type/carried/price/tagline/group/loose_box, [[byte_patch]].
//
// The kit's installer rewrites dirttown.exe and data.pack. Here:
//  * data: the mod's files become overrides; files its site edits and catalog entries change (site files,
//    ship.toml, shop.toml, ui/machines/<name>.jpg) are read from data.pack (or the override in force),
//    edited the kit's way, written to mods/.cache and served from there. data.pack is never written.
//  * code: the kit's exe changes are applied in memory at start (see PatchGame), for the game build the
//    kit was made for (0.1.0 6681a977bee2). They come from its dirttown_addons.py (kit_dec2.h); the code
//    the kit puts in a new exe section (.dtvar) runs from memory allocated next to the game instead.
#include "kit.h"
#include "inflate.h"
#include "mod_dirs.h"
#include "kit_dec2.h"
#include "kit_water.h"
#include "kit_bring.h"
#include "kit_excavator.h"
#include "kit_board.h"
#include "kit_models.h"
#include "ml_api.h"
#include "mod_config.h"
#include "kit_spawner.h"
#include "kit_notice.h"
#include "kit_stable.h"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;

#ifndef KIT_PACK_PATH
#define KIT_PACK_PATH(game) ((game) / "data.pack")
#endif

// ---- loose boxes (kit_thunks.asm calls these from the game's code)
// The kit's own code knows one loose box: it names every spawned box "w900box_<tick>" and loads
// machines/tipper_w900.toml for boxes with "w900" in their name or carried by a W900. Here every mod's loose
// box has its own row: spawned as <prefix><tick>, and a box whose name holds the prefix's first 4 characters
// loads that mod's file (tipper_ht75, tipper_w900...). Only the name counts, never the truck carrying it: a
// box a truck spawns with is named <truck>_<box> (0xEDD550), so a W900's own box holds "w900" anyway, and a
// saved box keeps its name (the save loader passes no carrier). A stock box stays a stock box on any truck.
struct GStr { const char* p; uint64_t n; };              // the game's std::string (libstdc++): pointer, length
// The catalog's tables (rows, aliases, the spawn list's classes and groups, their names) live in a block of their own
// after the kit's code and stubs (X + 0x5000), not in the kit's .dtvar layout, whose room held 24 mods' rows. The
// game bounds its catalog loops with one signed byte (cmp reg, 0x28: CAT_CMP), so 127 rows in all is the most it
// walks: the game's 40 and 87 of mods. The forward station's board takes 127 too (kit_board.cpp).
constexpr uint32_t kCatTotalMax = 127, kCatModMax = kCatTotalMax - 40;
constexpr uint32_t TB_CAT = 0x0, TB_ALIAS = 0x1000, TB_CLS = 0x3C00, TB_GRP = 0x4C00, TB_STR = 0x5000, kTabSize = 0x9000;
struct KitBox { char token[4]; uint64_t prefix; const char* row; uint32_t len; };
static KitBox g_kitBox[16];
static int g_kitBoxes = 0;
// Trailers of mods (a towed row with trailer = "<file>"): the game's order code knows only its 40 stock rows and
// stops with "'lowboy' is delivered alone and is no implement kind". The F6 menu spawns them as their stock class
// (bale_trailer) named <row>_<tick> instead (KitSpawnTrailer, kit_bring.cpp); the trailer factory hook (kit_models.cpp)
// then gives a trailer of that name its own spec, in play and when a save is loaded.
struct KitTow { const char* row; std::string name, cls; };
static std::vector<KitTow> g_kitTow;

extern "C" uint64_t g_kitTipBack, g_kitOrderBack, g_kitHudNext, g_kitLooseFlag;
extern "C" void KitTipThunk();
extern "C" void KitOrderThunk();
extern "C" void KitHudThunk();
extern "C" void KitHudLateThunk();
extern "C" uint64_t g_kitLateNext;
extern "C" uint64_t g_kitTrailerBack;
extern "C" void KitTrailerThunk();
extern "C" uint64_t g_kitVecFree;
extern "C" void KitHudRowsThunk();
extern "C" void KitTractorDrawThunk();
extern "C" void KitVoiceThunk();
extern "C" uint64_t g_kitVoiceNext, g_kitSynthNext;
extern "C" void KitStepThunk();
extern "C" uint64_t g_kitStepNext;
extern "C" void KitSynthThunk();
extern "C" void KitMouseThunk();
extern "C" uint64_t g_kitMouseNext;
extern "C" void KitItemSpyThunk();
extern "C" uint64_t g_kitItemOrig;

// <game>\mods\kit_boxnames.txt (optional, for setting up test scenes): "<box name> <token> [<n>]" a line, e.g.
// "hooklift_2_tipper ht75" gives the box a stock hook truck starts with on a site the HT75 tank's file; with <n> only
// the n-th truck (1-based, in the order the game builds them) whose box has that name. Two W900s on a site both
// name their boxes hooklift_w900_tipper.
struct BoxName { std::string name, token; int nth = 0; std::vector<uintptr_t> seen; };
static std::vector<BoxName> g_boxNames;
static bool g_boxNamesRead = false;
static int KitBoxByNameFile(const char* p, uint64_t n, uintptr_t carrier) {
    if (!g_boxNamesRead) {
        g_boxNamesRead = true;
        char exe[MAX_PATH] = ""; GetModuleFileNameA(nullptr, exe, MAX_PATH);
        std::string d = exe; d = d.substr(0, d.find_last_of("\\/") + 1) + "mods\\kit_boxnames.txt";
        if (FILE* f = fopen(d.c_str(), "rb")) {
            char line[256];
            while (fgets(line, sizeof line, f)) {
                char a[128] = "", b[16] = ""; int k = 0;
                if (sscanf(line, "%127s %15s %d", a, b, &k) >= 2 && a[0] != '#') g_boxNames.push_back({ a, b, k, {} });
            }
            fclose(f);
        }
    }
    std::string nm(p, (size_t)n);
    int hit = -1;
    for (auto& e : g_boxNames) {
        if (e.name != nm) continue;
        if (e.nth > 0) {
            auto it = std::find(e.seen.begin(), e.seen.end(), carrier);
            if (it == e.seen.end() || !carrier) { e.seen.push_back(carrier); it = e.seen.end() - 1; }
            if ((int)(it - e.seen.begin()) + 1 != e.nth) continue;
        }
        for (int b = 0; b < g_kitBoxes && hit < 0; b++)
            if (e.token.size() >= 4 && !memcmp(e.token.data(), g_kitBox[b].token, 4)) hit = b;
        if (hit >= 0) break;
    }
    return hit;
}

// the file a tipper-class box loads: one of the mods' boxes, or null for the game's own "tipper"
extern "C" const char* KitPickBox(const GStr* cls, const GStr* name, uintptr_t carrier, uint64_t* len) {
    __try {
        if (cls->n != 6 || memcmp(cls->p, "tipper", 6)) return nullptr;
        if (int b = KitBoxByNameFile(name->p, name->n, carrier); b >= 0) { *len = g_kitBox[b].len; return g_kitBox[b].row; }
        if (name->n >= 4)
            for (int b = 0; b < g_kitBoxes; b++)
                for (uint64_t i = 0; i + 4 <= name->n; i++)
                    if (!memcmp(name->p + i, g_kitBox[b].token, 4)) { *len = g_kitBox[b].len; return g_kitBox[b].row; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}

// the 8-character name prefix for an F6 order of catalog row `row` (its name pointer), 0 when it is no loose box
extern "C" uint64_t KitBoxPrefix(const char* row) {
    for (int b = 0; b < g_kitBoxes; b++) if (g_kitBox[b].row == row) return g_kitBox[b].prefix;
    return 0;
}

// The game's spawn (0x102DDD0) stops the game with "'lowboy' is delivered alone and is no implement kind" when a
// mod row's own name comes as the kind: it builds only the game's own classes (its 40 class rows; an attachment only
// when its class is an implement there). The request: +0x00 an order record or null, +0x08 kind std::string, +0x38
// name std::string. With a record the kind is the record's string at +0x00 (buffer or capacity at +0x10), without
// one the request's own. The F10 spawner never sends a row name, but the game's own order does: the shop (an
// attachment of a mod), the forward station's board (bring out a trailer you own), other mod menus. Such a request
// goes as the row's stock class instead; an empty name becomes <row>_<n>, so the trailer factory hook still gives a
// trailer the mod's spec (a name the caller gave stays: <row> or <row>_N get the spec).
// Mods' trailers: g_kitTow. Attachments of mods whose class is another (a bigger excavator_bucket): g_kitAtt.
struct KitAtt { std::string name, cls; };
static std::vector<KitAtt> g_kitAtt;
static kit::LogFn g_spawnLog = nullptr;                    // kit::Log, set where the spawn is patched
// a libstdc++ string set to s: in its own storage when that holds it (the short-string buffer at +0x10, 15
// characters, or a heap one whose capacity is at +0x10), else through the game's own assign 0x1AFCCD0
// (std::string::_M_assign(this, const string&)), which allocates with the game's heap: "excavator_bucket" is 16.
using KitAssignFn = void (*)(void* dst, const void* src);
static KitAssignFn g_strAssign = nullptr;                  // set where the spawn is patched, after its bytes are checked
static bool KitSetStr(uint8_t* str, const std::string& s) {
    GStr* g = (GStr*)str;
    const bool local = g->p == (const char*)(str + 0x10);
    if (local ? s.size() <= 15 : *(uint64_t*)(str + 0x10) >= s.size()) {
        memcpy((char*)g->p, s.c_str(), s.size() + 1); g->n = s.size();
        return true;
    }
    if (!g_strAssign) return false;
    GStr src{ s.c_str(), s.size() };
    g_strAssign(str, &src);
    return g->n == s.size() && !memcmp(g->p, s.data(), s.size());
}
static bool KitStrIs(const uint8_t* str, const std::string& s) {
    const GStr* g = (const GStr*)str;
    return g->p && g->n == s.size() && !memcmp(g->p, s.data(), s.size());
}
extern "C" void KitSpawnFix(uint8_t* req) {
    if (!g_spawnLog) return;
    kit::LogFn Log = g_spawnLog;
    __try {
        uint8_t* rec = *(uint8_t**)req;
        uint8_t* kinds[2] = { rec, req + 0x08 };           // the record's kind first: the game goes by it when there is one
        const std::string* row = nullptr; const std::string* cls = nullptr; const char* what = nullptr;
        for (uint8_t* k : kinds) {
            if (!k || row) continue;
            for (auto& t : g_kitTow) if (KitStrIs(k, t.name)) { row = &t.name; cls = &t.cls; what = "a mod's trailer"; break; }
            if (!row) for (auto& t : g_kitAtt) if (KitStrIs(k, t.name)) { row = &t.name; cls = &t.cls; what = "a mod's attachment"; break; }
        }
        if (!row) return;
        for (uint8_t* k : kinds)
            if (k && KitStrIs(k, *row) && !KitSetStr(k, *cls)) { Log("kit: a spawn of %s cannot go as %s", row->c_str(), cls->c_str()); return; }
        GStr* name = (GStr*)(req + 0x38);
        if (name->n == 0 && name->p == (const char*)(req + 0x48)) {
            char nm[16];
            snprintf(nm, sizeof nm, "%s_%u", row->c_str(), (unsigned)(GetTickCount() % 1000000u));
            memcpy(req + 0x48, nm, strlen(nm) + 1); name->n = strlen(nm);
        }
        Log("kit: a spawn of %s (%s) goes as its class %s, named %.*s", row->c_str(), what, cls->c_str(),
            (int)name->n, name->p ? name->p : "");
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// an F6 order the game's order code cannot do: a loose box or a trailer of a mod. 1 when it was spawned here.
extern "C" int KitOrderSpecial(std::uintptr_t site, const char* row) {
    if (KitBoxPrefix(row)) { KitSpawnLooseBox(site, row); return 1; }
    for (auto& t : g_kitTow)
        if (t.row == row) { KitSpawnTrailer(site, t.name.c_str(), t.cls.c_str()); return 1; }
    return 0;
}

namespace kit {
namespace {

LogFn Log = nullptr;
fs::path g_game;

std::string U8(const fs::path& p) { auto u = p.generic_u8string(); return std::string(u.begin(), u.end()); }
fs::path P(const std::string& u8) { return fs::path(std::u8string(u8.begin(), u8.end())); }
std::string Lower(std::string s) { for (auto& c : s) { c = (char)tolower((unsigned char)c); if (c == '\\') c = '/'; } return s; }

bool ReadAll(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss; ss << f.rdbuf(); out = ss.str();
    return true;
}
bool WriteAll(const fs::path& p, const std::string& data) {
    std::error_code ec; fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

// ================================================================== TOML (the part mod.toml files use)
struct TVal {
    enum Kind { None, Str, Int, Float, Bool, Arr } k = None;
    std::string s; long long i = 0; double f = 0; bool b = false; std::vector<TVal> a;
    double Num() const { return k == Int ? double(i) : f; }
};
using TTable = std::map<std::string, TVal>;
struct TDoc { TTable root; std::map<std::string, std::vector<TTable>> arrays; std::string err; };

struct TomlParser {
    const std::string& t; size_t p = 0; std::string err;
    explicit TomlParser(const std::string& s) : t(s) {}
    bool End() const { return p >= t.size(); }
    char C(size_t o = 0) const { return p + o < t.size() ? t[p + o] : '\0'; }
    bool Starts(const char* s) const { return t.compare(p, strlen(s), s) == 0; }
    void Ws() { while (!End() && (C() == ' ' || C() == '\t')) p++; }
    void WsNl() {                                         // whitespace, newlines and comments
        for (;;) {
            Ws();
            if (C() == '#') { while (!End() && C() != '\n') p++; }
            if (C() == '\n' || C() == '\r') { p++; continue; }
            break;
        }
    }
    void Fail(const char* m) { if (err.empty()) { size_t line = 1 + std::count(t.begin(), t.begin() + std::min(p, t.size()), '\n'); err = std::string(m) + " (line " + std::to_string(line) + ")"; } }
    static void Utf8(std::string& o, unsigned long cp) {
        if (cp < 0x80) o += char(cp);
        else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
        else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 0x3F)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
    }
    bool Escape(std::string& o) {                         // at the char after '\'
        char c = C(); p++;
        switch (c) {
        case 'b': o += '\b'; return true; case 't': o += '\t'; return true; case 'n': o += '\n'; return true;
        case 'f': o += '\f'; return true; case 'r': o += '\r'; return true; case '"': o += '"'; return true;
        case '\\': o += '\\'; return true; case 'e': o += '\x1b'; return true;
        case 'u': case 'U': {
            int n = c == 'u' ? 4 : 8; unsigned long cp = 0;
            for (int i = 0; i < n; i++, p++) {
                char h = C(); int v = isdigit((unsigned char)h) ? h - '0' : (h >= 'a' && h <= 'f') ? h - 'a' + 10 : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : -1;
                if (v < 0) { Fail("bad \\u escape"); return false; }
                cp = cp * 16 + v;
            }
            Utf8(o, cp); return true;
        }
        }
        Fail("bad escape"); return false;
    }
    bool String(std::string& o) {
        if (Starts("\"\"\"")) {                          // multi-line basic
            p += 3; if (C() == '\n') p++;
            for (;;) {
                if (End()) { Fail("unterminated \"\"\" string"); return false; }
                if (Starts("\"\"\"")) {                  // up to two quotes may come right before the closing three
                    size_t q = 0; while (q < 5 && C(q) == '"') q++;
                    o.append(q - 3, '"'); p += q;
                    return true;
                }
                char c = C();
                if (c == '\\') {
                    size_t q = p + 1;                     // line-ending backslash: skip whitespace up to the next text
                    while (q < t.size() && (t[q] == ' ' || t[q] == '\t')) q++;
                    if (q < t.size() && t[q] == '\n') {
                        p = q;
                        while (!End() && (C() == ' ' || C() == '\t' || C() == '\n')) p++;
                        continue;
                    }
                    p++; if (!Escape(o)) return false; continue;
                }
                o += c; p++;
            }
        }
        if (Starts("'''")) {                              // multi-line literal
            p += 3; if (C() == '\n') p++;
            size_t e = t.find("'''", p);
            if (e == std::string::npos) { Fail("unterminated ''' string"); return false; }
            while (e + 3 < t.size() && t[e + 3] == '\'') e++;
            o = t.substr(p, e - p); p = e + 3; return true;
        }
        if (C() == '"') {
            p++;
            for (;;) {
                if (End() || C() == '\n') { Fail("unterminated string"); return false; }
                char c = C();
                if (c == '"') { p++; return true; }
                if (c == '\\') { p++; if (!Escape(o)) return false; continue; }
                o += c; p++;
            }
        }
        if (C() == '\'') {
            p++;
            size_t e = t.find('\'', p);
            if (e == std::string::npos || t.find('\n', p) < e) { Fail("unterminated string"); return false; }
            o = t.substr(p, e - p); p = e + 1; return true;
        }
        return false;
    }
    bool Value(TVal& v) {
        char c = C();
        if (c == '"' || c == '\'') { v.k = TVal::Str; return String(v.s); }
        if (c == '[') {
            p++; v.k = TVal::Arr;
            for (;;) {
                WsNl();
                if (C() == ']') { p++; return true; }
                TVal e; if (!Value(e)) return false;
                v.a.push_back(std::move(e));
                WsNl();
                if (C() == ',') { p++; continue; }
                if (C() == ']') { p++; return true; }
                Fail("bad array"); return false;
            }
        }
        if (c == '{') {                                   // inline table: not used by mod.toml, skipped
            int depth = 0;
            do { if (C() == '{') depth++; else if (C() == '}') depth--; else if (C() == '"' || C() == '\'') { std::string s; if (!String(s)) return false; continue; } p++; } while (!End() && depth > 0);
            v.k = TVal::None; return true;
        }
        if (Starts("true")) { p += 4; v.k = TVal::Bool; v.b = true; return true; }
        if (Starts("false")) { p += 5; v.k = TVal::Bool; v.b = false; return true; }
        size_t s = p;
        while (!End() && (isalnum((unsigned char)C()) || strchr("+-._:", C()))) p++;
        std::string w = t.substr(s, p - s);
        w.erase(std::remove(w.begin(), w.end(), '_'), w.end());
        if (w.empty()) { Fail("missing value"); return false; }
        char* e = nullptr;
        if (w.size() > 2 && w[0] == '0' && (w[1] == 'x' || w[1] == 'o' || w[1] == 'b')) {
            v.k = TVal::Int; v.i = (long long)strtoull(w.c_str() + 2, &e, w[1] == 'x' ? 16 : w[1] == 'o' ? 8 : 2);
        } else if (w.find_first_of(".eE") != std::string::npos || w == "inf" || w == "nan" || w == "+inf" || w == "-inf") {
            v.k = TVal::Float; v.f = strtod(w.c_str(), &e);
        } else { v.k = TVal::Int; v.i = strtoll(w.c_str(), &e, 10); }
        if (!e || *e) { Fail("bad value"); return false; }
        return true;
    }
    bool Key(std::string& k) {
        Ws();
        k.clear();
        for (;;) {
            if (C() == '"' || C() == '\'') { std::string s; if (!String(s)) return false; k += s; }
            else { size_t s = p; while (!End() && (isalnum((unsigned char)C()) || C() == '_' || C() == '-')) p++; if (p == s) { Fail("bad key"); return false; } k += t.substr(s, p - s); }
            Ws();
            if (C() == '.') { p++; k += '.'; Ws(); continue; }
            return true;
        }
    }
    bool Parse(TDoc& d) {
        TTable* cur = &d.root;
        TTable ignored;
        for (;;) {
            WsNl();
            if (End()) break;
            if (Starts("[[")) {
                p += 2; std::string name; if (!Key(name)) break;
                if (!Starts("]]")) { Fail("bad [[table]]"); break; }
                p += 2;
                auto& v = d.arrays[name]; v.emplace_back(); cur = &v.back();
            } else if (C() == '[') {
                p++; std::string name; if (!Key(name)) break;
                if (C() != ']') { Fail("bad [table]"); break; }
                p++; ignored.clear(); cur = &ignored;   // plain tables: not used by mod.toml
            } else {
                std::string k; if (!Key(k)) break;
                if (C() != '=') { Fail("expected ="); break; }
                p++; Ws();
                TVal v; if (!Value(v)) break;
                (*cur)[k] = std::move(v);
            }
            Ws();
            if (C() == '#') while (!End() && C() != '\n') p++;
            if (!End() && C() != '\n') { Fail("junk after a value"); break; }
        }
        d.err = err;
        return err.empty();
    }
};

bool ParseToml(std::string text, TDoc& d) {
    size_t w = 0;                                        // CRLF -> LF, like Python's tomllib
    for (size_t r = 0; r < text.size(); r++) { if (text[r] == '\r' && r + 1 < text.size() && text[r + 1] == '\n') continue; text[w++] = text[r]; }
    text.resize(w);
    if (text.size() >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) text.erase(0, 3);
    TomlParser tp(text);
    return tp.Parse(d);
}
const TVal* Get(const TTable& t, const char* k) { auto it = t.find(k); return it == t.end() ? nullptr : &it->second; }
std::string GetS(const TTable& t, const char* k, const std::string& def = "") { auto v = Get(t, k); return v && v->k == TVal::Str ? v->s : def; }
bool Has(const TTable& t, const char* k) { return Get(t, k) != nullptr; }

// ================================================================== data.pack (format from the kit's tools)
const uint8_t kKey[32] = { 0x13,0xd2,0x7a,0x8a,0xdf,0x02,0x2f,0x76,0xca,0xc1,0x0a,0x0a,0x53,0xbe,0xc4,0x44,
                           0xb6,0xd5,0x16,0x5d,0x27,0xbf,0xf9,0x68,0x5e,0xe5,0x5d,0x3f,0xec,0xd6,0xf7,0x5a };
void Xor(uint8_t* b, size_t n, uint64_t off) { for (size_t i = 0; i < n; i++) b[i] ^= kKey[(off + i) & 31]; }

using dtz::Inflate;                                      // raw DEFLATE: inflate.h (zip mods use it too)

struct PackEntry { uint8_t flag; uint64_t off, raw, stored; };
struct Pack {
    FILE* f = nullptr;
    std::map<std::string, PackEntry> idx;
    ~Pack() { if (f) fclose(f); }
    bool Open(const fs::path& p) {
        f = _wfopen(p.c_str(), L"rb");
        if (!f) return false;
        uint8_t head[32];
        if (fread(head, 1, 32, f) != 32 || memcmp(head, "DIGP", 4)) return false;
        Xor(head + 4, 20, 4);
        uint32_t ver; uint64_t io, il;
        memcpy(&ver, head + 4, 4); memcpy(&io, head + 8, 8); memcpy(&il, head + 16, 8);
        if (ver != 1 || il > (64u << 20)) return false;
        std::vector<uint8_t> b(il);
        if (_fseeki64(f, (long long)io, SEEK_SET) || fread(b.data(), 1, il, f) != il) return false;
        Xor(b.data(), il, io);
        size_t q = 4; uint32_t n; memcpy(&n, b.data(), 4);
        for (uint32_t i = 0; i < n; i++) {
            if (q + 2 > il) return false;
            uint16_t l; memcpy(&l, &b[q], 2); q += 2;
            if (q + l + 25 > il) return false;
            std::string name((const char*)&b[q], l); q += l;
            PackEntry e; e.flag = b[q++];
            memcpy(&e.off, &b[q], 8); memcpy(&e.raw, &b[q + 8], 8); memcpy(&e.stored, &b[q + 16], 8); q += 24;
            idx[Lower(name)] = e;
        }
        return q == il;
    }
    bool Read(const std::string& rel, std::string& out) {
        auto it = idx.find(rel);
        if (it == idx.end() || !f) return false;
        auto& e = it->second;
        std::vector<uint8_t> b(e.stored);
        if (_fseeki64(f, (long long)e.off, SEEK_SET) || fread(b.data(), 1, b.size(), f) != b.size()) return false;
        Xor(b.data(), b.size(), e.off);
        if (!e.flag) { out.assign((const char*)b.data(), b.size()); return true; }
        Inflate z; z.in = b.data(); z.n = b.size(); z.out.reserve(e.raw);
        if (!z.Run() || z.out.size() != e.raw) return false;
        out = std::move(z.out);
        return true;
    }
};

// ================================================================== the mods
struct CatEntry { std::string name, display, cls, kind, type, carried, group, boxPrefix; bool loose = false; std::string mod, trailer; };
std::vector<std::string> g_codeMods;                      // mods with events = [...] (engine changes: the loader's build only)
struct Edit { std::string mod, file; bool hasFind = false, hasRep = false, hasApp = false; std::string find, rep, app, copyFrom, listAdd, shipKind, spawnerDisplay; };
struct BytePatch { std::string mod; uint64_t va = 0; std::string oldHex, newHex; };

std::vector<CatEntry> g_cat;
std::vector<BytePatch> g_bp;
std::map<std::string, SpawnerReplacement> g_spawnerReplacements;
int g_kitMods = 0;

std::string HexClean(std::string s) { s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return isspace((unsigned char)c); }), s.end()); return Lower(s); }

bool Skipped(const std::string& rel, bool topLevel) {   // files of a kit mod that are not game files
    std::string l = Lower(rel);
    if (topLevel && (l == "mod.toml" || l == "readme.txt" || l == "readme.md")) return true;
    if (l.rfind("docs/", 0) == 0) return true;
    if (l.rfind("loader/", 0) == 0) return true;          // the copy of the loader every mod carries (loader.cpp)
    if (topLevel && (l.size() > 4 && (l.compare(l.size() - 4, 4, ".dll") == 0 || l.compare(l.size() - 4, 4, ".zip") == 0))) return true;
    return false;
}

}  // namespace

const SpawnerReplacement* FindSpawnerReplacement(const char* id) {
    const auto found = g_spawnerReplacements.find(id);
    return found == g_spawnerReplacements.end() ? nullptr : &found->second;
}

void LoadMods(const fs::path& game, std::map<std::string, std::string>& over, LogFn log) {
    Log = log; g_game = game;
    std::error_code ec;
    fs::path cache = game / "mods" / ".cache";
    fs::remove_all(cache, ec);

    std::vector<fs::path> dirs;                           // mods (folders and zips, mod_dirs.cpp), then the kit's own folder
    for (auto& d : mods::Dirs()) if (fs::is_regular_file(d / "mod.toml", ec)) dirs.push_back(d);
    {
        std::vector<fs::path> here;
        for (auto& e : fs::directory_iterator(game / "DirtTownSpawnMenu" / "mods", ec))
            if (e.is_directory() && fs::is_regular_file(e.path() / "mod.toml", ec)) here.push_back(e.path());
        std::sort(here.begin(), here.end());
        dirs.insert(dirs.end(), here.begin(), here.end());
    }
    if (dirs.empty()) return;

    std::vector<Edit> edits;
    std::map<std::string, std::string> owner;            // rel -> mod that added it
    std::set<std::string> names;
    for (auto& d : dirs) {
        std::string text, dn = U8(d.filename());
        TDoc doc;
        if (!ReadAll(d / "mod.toml", text) || !ParseToml(text, doc)) { Log("kit mod %s: mod.toml not read: %s", dn.c_str(), doc.err.c_str()); continue; }
        std::string name = GetS(doc.root, "name", dn);
        if (auto v = Get(doc.root, "enabled"); v && v->k == TVal::Bool && !v->b) { Log("kit mod %s: enabled = false, skipped", name.c_str()); continue; }
        if (std::string need = GetS(doc.root, "loader"); !need.empty()) {
            int a = 0, b = 0, ha = 0, hb = 0;
            sscanf_s(need.c_str(), "%d.%d", &a, &b); sscanf_s(ModLoaderVersion(), "%d.%d", &ha, &hb);
            if (a > ha || (a == ha && b > hb)) Log("kit mod %s: made for Mod Loader %s or newer (this is %s): update the loader", name.c_str(), need.c_str(), ModLoaderVersion());
        }
        // a code mod's events (sdk/modloader.h) and settings (mod_configs\<folder>.ini)
        if (auto v = Get(doc.root, "events"); v && v->k == TVal::Arr) {
            std::vector<std::string> ev;
            for (auto& e : v->a) if (e.k == TVal::Str) ev.push_back(e.s);
            ml::Declare(dn, ev);
            if (!ev.empty()) g_codeMods.push_back(name);
        }
        if (auto it = doc.arrays.find("setting"); it != doc.arrays.end()) {
            std::vector<cfg::Setting> st;
            for (auto& s : it->second) {
                cfg::Setting e{ GetS(s, "name"), GetS(s, "default"), GetS(s, "help") };
                if (auto d = Get(s, "default"); d && (d->k == TVal::Int || d->k == TVal::Float || d->k == TVal::Bool)) {
                    char b[48];
                    if (d->k == TVal::Bool) snprintf(b, sizeof b, "%s", d->b ? "true" : "false");
                    else if (d->k == TVal::Int) snprintf(b, sizeof b, "%lld", (long long)d->i);
                    else snprintf(b, sizeof b, "%g", d->Num());
                    e.def = b;
                }
                if (!e.name.empty()) st.push_back(e);
            }
            if (!st.empty()) cfg::Declare(dn.c_str(), name.c_str(), st);
        }
        bool loaderLayout = fs::is_directory(d / "override", ec);     // mods/<mod>/override/...: the loader already has its files
        fs::path files = loaderLayout ? d / "override" : d;
        std::string missing;
        if (auto v = Get(doc.root, "needs"); v && v->k == TVal::Arr)
            for (auto& n : v->a) if (n.k == TVal::Str && !fs::is_regular_file(files / P(n.s), ec)) missing += (missing.empty() ? "" : ", ") + n.s;
        if (!missing.empty()) { Log("kit mod %s: skipped, missing %s (see its README)", name.c_str(), missing.c_str()); continue; }

        int nfiles = 0;
        std::map<std::string, std::string> mine;
        if (!loaderLayout) {
            for (auto it = fs::recursive_directory_iterator(d, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (!it->is_regular_file()) continue;
                std::string rel = U8(fs::relative(it->path(), d));
                if (Skipped(rel, it.depth() == 0)) continue;
                mine[Lower(rel)] = U8(it->path());
            }
            for (auto& [rel, abs] : mine) {
                auto o = owner.find(rel);
                if (o != owner.end()) Log("kit mod %s: CONFLICT, %s also comes from %s (%s wins)", name.c_str(), rel.c_str(), o->second.c_str(), name.c_str());
                else if (over.count(rel)) Log("kit mod %s: %s replaces the override from another mod", name.c_str(), rel.c_str());
                owner[rel] = name; over[rel] = abs; nfiles++;
            }
        }
        g_kitMods++;

        int ne = 0, nc = 0, nb = 0;
        if (auto it = doc.arrays.find("excavator_bucket"); it != doc.arrays.end()) {
            for (auto& row : it->second) {
                const auto id = GetS(row,"id");
                const std::string spec = "machines/" + id + ".toml";
                if (!mine.count(spec) || !kit::excavator::AddBucket({id,GetS(row,"display"),name,spec}))
                    Log("kit mod %s: excavator bucket %s skipped (id, display, or spec)",name.c_str(),id.c_str());
            }
        }
        if (auto it = doc.arrays.find("site_edit"); it != doc.arrays.end())
            for (auto& t : it->second) {
                Edit e; e.mod = name; e.file = Lower(GetS(t, "file"));
                if (e.file.empty()) { Log("kit mod %s: a [[site_edit]] without file, skipped", name.c_str()); continue; }
                if (Has(t, "find")) { e.hasFind = true; e.find = GetS(t, "find"); }
                if (Has(t, "replace")) { e.hasRep = true; e.rep = GetS(t, "replace"); }
                if (Has(t, "append")) { e.hasApp = true; e.app = GetS(t, "append"); }
                if (mods::GameHasMods() && e.hasFind && e.hasRep)
                    e.spawnerDisplay = GetS(t, "spawner_display");
                edits.push_back(e); ne++;
            }
        // a game with its own mods has no use for the kit's machines (the loader's engine changes are not made there):
        // their store rows and ship.toml edits stay out too, so the game's data stays its own
        if (auto it = doc.arrays.find("catalog"); it != doc.arrays.end() && mods::GameHasMods() && !it->second.empty())
            Log("kit mod %s: %zu catalog entries not used: this game has its own mods (an official version of the mod goes "
                "in the game's mods folder)", name.c_str(), it->second.size());
        else if (it != doc.arrays.end())
            for (auto& t : it->second) {
                CatEntry c; c.mod = name;
                c.name = GetS(t, "name"); c.display = GetS(t, "display"); c.cls = GetS(t, "class"); c.kind = GetS(t, "kind");
                c.type = GetS(t, "type", "machine"); c.carried = GetS(t, "carried"); c.group = GetS(t, "group");
                if (auto v = Get(t, "loose_box"); v && v->k == TVal::Bool) c.loose = v->b;
                c.boxPrefix = GetS(t, "box_prefix");
                c.trailer = GetS(t, "trailer");
                auto flag = [&](const char* k) { auto v = Get(t, k); return v && v->k == TVal::Bool && v->b; };
                auto num = [&](const char* k) { auto v = Get(t, k); return v && (v->k == TVal::Int || v->k == TVal::Float) ? (float)v->Num() : 0.f; };
                std::string voice = GetS(t, "voice");
                const char* why = nullptr;
                if (c.name.empty() || c.display.empty()) why = "it needs a name and a display";
                else if (names.count(c.name)) why = "its name is used twice";
                else if (c.type != "machine" && c.type != "attachment" && c.type != "towed") why = "type must be machine, attachment or towed";
                else if (!c.kind.empty() && !mine.count(Lower("machines/" + c.cls + "_" + c.kind + ".toml")) &&
                         !(loaderLayout && fs::is_regular_file(files / "machines" / P(c.cls + "_" + c.kind + ".toml"), ec)))
                    why = "machines/<class>_<kind>.toml is not in the mod";
                else if (!c.trailer.empty() && (c.type != "towed" || (!mine.count(Lower("machines/" + c.trailer)) &&
                         !(loaderLayout && fs::is_regular_file(files / "machines" / P(c.trailer), ec)))))
                    why = "trailer = \"<file>\" needs type = \"towed\" and machines/<file> in the mod";
                else if (g_cat.size() >= kCatModMax) why = "too many catalog entries (87 at most)";
                if (why) { Log("kit mod %s: catalog %s skipped: %s", name.c_str(), c.name.c_str(), why); continue; }
                names.insert(c.name);
                if (!c.trailer.empty()) {                // our own trailer spec (kit_models.cpp): one more file in the tractor's list
                    std::string tt, spec; float eye[3] = {};
                    fs::path tp = loaderLayout ? files / "machines" / P(c.trailer) : P(mine[Lower("machines/" + c.trailer)]);
                    if (!ReadAll(tp, tt) || !kit::models::TrailerInfo(tt, spec, eye)) {
                        Log("kit mod %s: catalog %s skipped: %s has no name = \"...\" or no [frame] eye", name.c_str(), c.name.c_str(), c.trailer.c_str());
                        continue;
                    }
                    kit::models::AddTrailer(c.name, spec, eye);
                    Edit e{ "catalog " + c.name, "machines/tractor.toml" }; e.listAdd = c.trailer;
                    edits.push_back(e);
                    // the trailer spawns as its stock class: that class must be shippable on every map (ship.toml
                    // [items]); a map without it refuses the spawn ("this machine cannot be spawned")
                    Edit k{ "catalog " + c.name, "ship.toml" }; k.shipKind = spec;
                    edits.push_back(k);
                    Log("kit mod %s: trailer %s: machines/%s (a %s with eye %.2f %.2f %.2f) joins the tractor's [trailer] files",
                        name.c_str(), c.name.c_str(), c.trailer.c_str(), spec.c_str(), eye[0], eye[1], eye[2]);
                }
                if (!c.loose) edits.push_back({ "catalog " + c.name, "ship.toml", true, true, false, "[items]\n", "[items]\n" + c.name + " = [\"" + c.name + "\"]\n" });
                // a row of another class (tractor_haul is a "tractor") spawns by that class when the spawner makes one
                // itself (another one, or brought to you while you sit in a machine): the class shippable on every map
                if (!c.loose && c.trailer.empty() && !c.cls.empty() && c.cls != c.name) {
                    Edit k{ "catalog " + c.name, "ship.toml" }; k.shipKind = c.cls;
                    edits.push_back(k);
                }
                if (auto v = Get(t, "price"); v && (v->k == TVal::Int || v->k == TVal::Float)) {
                    std::string tag = GetS(t, "tagline"); std::replace(tag.begin(), tag.end(), '"', '\'');
                    char pr[64]; snprintf(pr, sizeof pr, "%.1f", v->Num());
                    Edit e{ "catalog " + c.name, "shop.toml" }; e.hasApp = true;
                    e.app = "[" + c.name + "]\nprice = " + pr + "\ntagline = \"" + tag + "\"";
                    edits.push_back(e);
                }
                std::string img = "ui/machines/" + Lower(c.name) + ".jpg";
                if (!over.count(img) && !c.cls.empty()) { Edit e{ "catalog " + c.name, img }; e.copyFrom = "ui/machines/" + Lower(c.cls) + ".jpg"; edits.push_back(e); }
                if (!voice.empty()) kit::models::AddVoice(c.name, voice, num("voice_turbo"), num("voice_gain"), num("voice_spool"));
                if (flag("dump_only")) kit::models::AddDumpOnly(c.name, flag("lift_axle_up"));
                if (flag("water_tank")) kit::water::AddTank(c.name);
                if (flag("anti_tip")) kit::stable::Add(c.name, num("anti_tip_strength"));
                g_cat.push_back(c); nc++;
            }
        if (auto it = doc.arrays.find("byte_patch"); it != doc.arrays.end())
            for (auto& t : it->second) {
                auto sz = Get(t, "exe_size"), va = Get(t, "va");
                if (!sz || !va || sz->k != TVal::Int || va->k != TVal::Int || (uint64_t)sz->i != kit2::kExeSize) continue;
                g_bp.push_back({ name, (uint64_t)va->i, HexClean(GetS(t, "old")), HexClean(GetS(t, "new")) }); nb++;
            }
        Log("kit mod %s %s: %d file(s), %d site edit(s), %d catalog entr%s, %d exe patch(es)%s", name.c_str(),
            GetS(doc.root, "version").c_str(), nfiles, ne, nc, nc == 1 ? "y" : "ies", nb, loaderLayout ? " (files from its override folder)" : "");
    }
    // the water tanks' keys (kit_water.cpp): only when a water tank is installed (water_tank = true, or an HT75 box)
    bool tanks = kit::water::Tanks() > 0;
    for (auto& c : g_cat) tanks |= Lower(c.name + c.boxPrefix).find("ht75") != std::string::npos;
    if (tanks)
        cfg::Declare("water_tanks", "Water tank keys (water tanker trailers and the HT75 water tank)", {
            { "fill from water", "Alt+I", "Driving a water tank: turns filling from the water you are parked in on or off." },
            { "spray it out", "Alt+O", "Driving a water tank: turns spraying the water out on or off." } });
    if (edits.empty()) return;

    // edited copies of game files, in the order the kit applies them
    Pack pack;
    bool havePack = pack.Open(KIT_PACK_PATH(game));
    if (!havePack) Log("kit: data.pack could not be read: site edits and catalog entries are not applied");
    std::map<std::string, std::string> text;              // rel -> edited content so far
    std::map<std::string, SpawnerReplacement> spawnerLabels;
    std::vector<std::string> order;
    std::set<std::string> broken;
    auto base = [&](const std::string& rel, std::string& out) -> bool {
        auto o = over.find(rel);
        if (o != over.end()) return ReadAll(P(o->second), out);
        return havePack && pack.Read(rel, out);
    };
    for (auto& e : edits) {
        if (!e.copyFrom.empty()) {
            std::string b;
            if (base(e.copyFrom, b)) { text[e.file] = b; order.push_back(e.file); }
            continue;
        }
        if (broken.count(e.file)) continue;
        if (!text.count(e.file)) {
            std::string b;
            if (!base(e.file, b)) { Log("kit: %s edits %s, which is not in the game: skipped", e.mod.c_str(), e.file.c_str()); broken.insert(e.file); continue; }
            text[e.file] = b; order.push_back(e.file);
        }
        std::string& s = text[e.file];
        if (!e.shipKind.empty()) {                        // ship.toml: kind = ["kind"] under [items], unless it is there
            if (s.find("\n" + e.shipKind + " =") != std::string::npos || s.rfind(e.shipKind + " =", 0) == 0) continue;
            size_t it = s.find("[items]\n");
            if (it == std::string::npos) { Log("kit: %s: ship.toml has no [items]: %s not made spawnable", e.mod.c_str(), e.shipKind.c_str()); continue; }
            s.insert(it + 8, e.shipKind + " = [\"" + e.shipKind + "\"]\n");
            Log("kit: %s: %s made spawnable on every map (ship.toml)", e.mod.c_str(), e.shipKind.c_str());
            continue;
        }
        if (!e.listAdd.empty()) {                         // [trailer] files = [...]: one more file at the end
            size_t sec = s.find("\n[trailer]"), key = sec == std::string::npos ? sec : s.find("\nfiles", sec + 1);
            size_t nextSec = sec == std::string::npos ? sec : s.find("\n[", sec + 1);
            size_t open = key == std::string::npos ? key : s.find('[', key), close = open == std::string::npos ? open : s.find(']', open);
            if (key == std::string::npos || (nextSec != std::string::npos && key > nextSec) || close == std::string::npos) {
                Log("kit: %s: %s has no [trailer] files list: %s not added", e.mod.c_str(), e.file.c_str(), e.listAdd.c_str());
                continue;
            }
            bool empty = s.find_first_not_of(" \t\r\n", open + 1) == close;
            s.insert(close, (empty ? "\"" : ", \"") + e.listAdd + "\"");
            continue;
        }
        if (e.hasFind) {
            size_t n = 0, at = std::string::npos;
            if (!e.find.empty()) for (size_t q = s.find(e.find); q != std::string::npos; q = s.find(e.find, q + 1)) { if (!n) at = q; n++; }
            if (n != 1) { Log("kit: %s, edit on %s: the text to find occurs %zu times (needs exactly 1), edit skipped", e.mod.c_str(), e.file.c_str(), n); continue; }
            s.replace(at, e.find.size(), e.hasRep ? e.rep : "");
            if (!e.spawnerDisplay.empty()) spawnerLabels[e.file] = { e.spawnerDisplay, e.mod };
        }
        if (e.hasApp) {
            while (!s.empty() && s.back() == '\n') s.pop_back();
            std::string a = e.app;
            while (!a.empty() && a.front() == '\n') a.erase(0, 1);
            while (!a.empty() && a.back() == '\n') a.pop_back();
            s += "\n\n" + a + "\n";
        }
    }
    for (auto& rel : order) {
        if (!text.count(rel)) continue;
        fs::path out = cache / P(rel);
        if (!WriteAll(out, text[rel])) { Log("kit: could not write %s", U8(out).c_str()); continue; }
        over[rel] = U8(out);
        const auto label = spawnerLabels.find(rel);
        if (label != spawnerLabels.end() && rel.starts_with("machines/") && rel.ends_with(".toml")) {
            const std::string id = rel.substr(9, rel.size() - 14);
            g_spawnerReplacements.emplace(id, label->second);
        }
        text.erase(rel);
        Log("kit: %s edited -> %s", rel.c_str(), U8(out).c_str());
    }
}

// ================================================================== the exe changes (build 9b728dc85f75, ported from 6681a977bee2; addresses in comments are 6681a977bee2 ones)
namespace {
uint8_t* g_ib;
bool Call5Is(uint32_t at, uint64_t target) {
    const uint8_t* p = g_ib + at;
    return p[0] == 0xE8 && (int64_t)(at + 5) + *(const int32_t*)(p + 1) == (int64_t)target;
}
bool BytesAre(uint32_t at, const char* hex) {
    size_t n = strlen(hex) / 2;
    for (size_t i = 0; i < n; i++) {
        unsigned v; sscanf_s(hex + 2 * i, "%2x", &v);
        if (g_ib[at + i] != v) return false;
    }
    return true;
}
std::vector<uint8_t> Hex(const std::string& h) {
    std::vector<uint8_t> b;
    for (size_t i = 0; i + 1 < h.size(); i += 2) { unsigned v; sscanf_s(h.c_str() + i, "%2x", &v); b.push_back((uint8_t)v); }
    return b;
}
int32_t Rel(const uint8_t* from_next, const uint8_t* to) { return (int32_t)(to - from_next); }
bool Near(const uint8_t* a, const uint8_t* b) { int64_t d = a - b; return d > -0x7FF00000LL && d < 0x7FF00000LL; }

struct Writer {                                          // writes into the game's code, one region at a time
    int n = 0;
    void Put(uint32_t at, const void* src, size_t len) {
        DWORD old;
        VirtualProtect(g_ib + at, len, PAGE_EXECUTE_READWRITE, &old);
        memcpy(g_ib + at, src, len);
        VirtualProtect(g_ib + at, len, old, &old);
        ml::LoaderWrote(g_ib + at, len);
        FlushInstructionCache(GetCurrentProcess(), g_ib + at, len);
        n++;
    }
    void Call(uint32_t at, const uint8_t* to) { uint8_t b[5] = { 0xE8 }; *(int32_t*)(b + 1) = Rel(g_ib + at + 5, to); Put(at, b, 5); }
    void Jmp(uint32_t at, const uint8_t* to, int nops) { uint8_t b[16] = { 0xE9 }; *(int32_t*)(b + 1) = Rel(g_ib + at + 5, to); memset(b + 5, 0x90, nops); Put(at, b, 5 + nops); }
    void Disp(uint32_t dispAt, uint32_t nextAt, const uint8_t* to) { int32_t d = Rel(g_ib + nextAt, to); Put(dispAt, &d, 4); }
};
}  // namespace

// the kit's exe changes on the image mapped at `ib` (the game; a test maps a copy). Returns the kit code's address.
uint8_t* PatchImage(uint8_t* ib) {
    using namespace kit2;
    g_ib = ib;
    auto nt = (IMAGE_NT_HEADERS*)(g_ib + ((IMAGE_DOS_HEADER*)g_ib)->e_lfanew);

    // ---- every place the kit changes must hold what the kit expects, or nothing is changed
    std::string bad;
    auto need = [&](bool ok, const char* what, uint32_t at) { if (!ok && bad.empty()) { char b[128]; snprintf(b, sizeof b, "%s at +0x%X", what, at); bad = b; } };
    need(nt->OptionalHeader.SizeOfImage == kDtvarRva, "image size", 0);
    need(!memcmp(g_ib + RESOLVER_VA, ORIGINAL, sizeof ORIGINAL), "variant lookup", RESOLVER_VA);
    for (auto va : LOADER_CALLS) need(Call5Is(va, STRCTOR_VA), "machine file call", va);
    need(Call5Is(W900_CALL_VA, LOOKAT_VA), "hooklift ram call", W900_CALL_VA);
    for (auto va : VSLOT_CALLS) need(Call5Is(va, RESOLVER_VA), "spec slot call", va);
    need(BytesAre(TIPCAVE_SITE, "4c8b6b08488b03"), "box file code", TIPCAVE_SITE);
    need(BytesAre(ALIAS_SITE, kAliasLea) && Call5Is(ALIAS_SITE + 8, CLS_FN), "spawn lookup", ALIAS_SITE);
    need(BytesAre(ALIASB_SITE, "4889e9") && Call5Is(ALIASB_SITE + 3, CLS_FN), "site lookup", ALIASB_SITE);
    need(BytesAre(LOOK_SITE, kLookOld), "class lookup", LOOK_SITE);
    need(Call5Is(EDTICK_SITE, EDTICK_FN), "editor spawn call", EDTICK_SITE);
    for (auto va : CAT_END_REFS) {
        const uint8_t* p = g_ib + va;
        need((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && va + 7 + *(const int32_t*)(p + 3) == CAT_VA + 0x500, "catalog end ref", va);
    }
    std::vector<uint32_t> catCmp;
    for (auto va : CAT_CMP) {
        int k = -1;
        for (int i = 0; i < 3; i++) if (g_ib[va + i] == 0x83) { k = i; break; }
        need(k >= 0 && g_ib[va + k + 2] == 0x28 && (g_ib[va + k + 1] & 0xF8) == 0xF8, "catalog bound", va);
        catCmp.push_back(va + k + 2);
    }
    std::vector<uint32_t> catEnd;
    for (auto va : CAT_END) {
        int k = -1;
        for (int i = 0; i <= 4; i++) if (!memcmp(g_ib + va + i, "\x00\x05\x00\x00", 4)) { k = i; break; }
        need(k >= 0, "catalog size", va);
        catEnd.push_back(va + k);
    }
    for (auto [refs, n, old] : { std::tuple{ CLS_REFS, std::size(CLS_REFS), CLS_VA }, std::tuple{ GRP_REFS, std::size(GRP_REFS), GRP_VA } })
        for (size_t i = 0; i < n; i++) {
            const uint8_t* p = g_ib + refs[i];
            need((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && refs[i] + 7 + *(const int32_t*)(p + 3) == old, "spawn list ref", refs[i]);
        }
    for (auto va : CLS_CMP) need(g_ib[va + 1] == 0x83 && g_ib[va + 3] == 0x0D, "spawn list bound", va);
    std::vector<std::pair<uint32_t, int>> catRefs;     // rip-relative leas of the catalog (disp position, +0 / +8)
    int hits = 0;
    for (uint32_t i = TEXT_RVA; i + 6 < TEXT_RVA + TEXT_VSIZE; i++) {
        if (g_ib[i] != 0x8D || (g_ib[i + 1] & 0xC7) != 0x05) continue;
        int64_t t = (int64_t)i + 6 + *(const int32_t*)(g_ib + i + 2);
        if (t == CAT_VA) { hits += 1; catRefs.push_back({ i + 2, 0 }); }
        else if (t == CAT_VA + 8) { hits += 100; catRefs.push_back({ i + 2, 8 }); }
    }
    need(hits == (int)CAT_REFS, "catalog references", (uint32_t)hits);
    bool menuOk = Call5Is(MENU_SITE, MENU_HUD) && BytesAre(MOUSE_SITE, kMouseOld) && Call5Is(PAINT_SITE, PAINT_OLD);
    std::vector<std::pair<BytePatch, std::vector<uint8_t>>> bps;
    for (auto& b : g_bp) {
        auto o = Hex(b.oldHex), nw = Hex(b.newHex);
        uint32_t at = (uint32_t)(b.va - 0x140000000ull);
        bool ok = !o.empty() && o.size() == nw.size() && at >= TEXT_RVA && at + o.size() < kDtvarRva && !memcmp(g_ib + at, o.data(), o.size());
        if (!ok) { Log("kit mod %s: exe patch at 0x%llx does not match this game, not applied", b.mod.c_str(), (unsigned long long)b.va); continue; }
        bps.push_back({ b, nw });
    }
    if (!bad.empty()) { Log("kit: the game's code is not what the kit expects (%s): engine changes NOT applied", bad.c_str()); return nullptr; }

    // ---- the kit's .dtvar section, in memory next to the game
    uint8_t* X = nullptr;
    for (uintptr_t a = ((uintptr_t)g_ib + kDtvarRva + 0xFFFF) & ~(uintptr_t)0xFFFF; a < (uintptr_t)g_ib + kDtvarRva + 0x20000000; a += 0x10000)
        if ((X = (uint8_t*)VirtualAlloc((void*)a, kDtvarSize + 0x1000 + kTabSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) break;
    if (!X || !Near(X, g_ib) || !Near(X + kDtvarSize + 0x1000 + kTabSize, g_ib + TEXT_RVA)) { Log("kit: no memory near the game for the kit's code: engine changes NOT applied"); return nullptr; }
    std::vector<uint8_t> d(kDtvarSize, 0);
    uint8_t* const T = X + kDtvarSize + 0x1000;          // the catalog's tables (after the stubs)
    std::vector<uint8_t> t(kTabSize, 0);
    for (auto& pc : PIECES) memcpy(&d[pc.off], pc.p, pc.n);
    const int64_t delta = (X - g_ib) - (int64_t)kDtvarRva;            // how far the code moved, relative to the game
    for (auto f : FIXUPS) *(int32_t*)&d[f] = (int32_t)(*(int32_t*)&d[f] - delta);
    const uint64_t oldD = 0x140000000ull + kDtvarRva;
    for (auto f : ABSPTRS) *(uint64_t*)&d[f] = (uint64_t)X + (*(uint64_t*)&d[f] - oldD);
    std::vector<uint32_t> aliasLeas;                    // lea r64, [rip + O_ALIAS_TAB] in the kit's code (5: alias, aliasb, look, edtick, box)
    for (uint32_t i = 0; i + 7 <= kDtvarSize; i++)
        if ((d[i] == 0x48 || d[i] == 0x4C) && d[i + 1] == 0x8D && (d[i + 2] & 0xC7) == 0x05 && (int64_t)i + 7 + *(int32_t*)&d[i + 3] == (int64_t)O_ALIAS_TAB)
            aliasLeas.push_back(i);
    if (aliasLeas.size() != 5) {
        VirtualFree(X, 0, MEM_RELEASE);
        Log("kit: the kit's alias code is not what was expected (%zu references): engine changes NOT applied", aliasLeas.size());
        return nullptr;
    }
    // the F6 menu tells mod rows from stock rows by the low 32 bits of the name pointer
    auto rdata = IMAGE_FIRST_SECTION(nt);
    uint64_t lo = UINT64_MAX;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) if (!(rdata[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) lo = std::min<uint64_t>(lo, (uint64_t)g_ib + rdata[i].VirtualAddress);
    bool cmpOk = d[O_MENU_CMP - 2] == 0x81 && d[O_MENU_CMP - 1] == 0x3F && (lo >> 32) == (((uint64_t)T + kTabSize) >> 32)
              && ((uint64_t)X >> 32) == (((uint64_t)T + kTabSize) >> 32);
    if (cmpOk) *(uint32_t*)&d[O_MENU_CMP] = (uint32_t)(uint64_t)X;
    if (!cmpOk && menuOk) { menuOk = false; Log("kit: the F6 menu cannot tell mod rows from stock ones at this address: F6 menu off"); }

    // ---- catalog: the stock rows, then the mods' rows (no stock row moves or goes away)
    uint32_t sp = TB_STR;
    bool full = false;
    auto put = [&](const std::string& s) -> std::pair<uint64_t, uint64_t> {
        if (sp + s.size() + 1 > kTabSize) { full = true; return { 0, 0 }; }
        memcpy(&t[sp], s.c_str(), s.size() + 1);
        uint64_t p = (uint64_t)T + sp; sp += (uint32_t)s.size() + 1;
        return { p, s.size() };
    };
    auto lower = [](std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; };
    const uint32_t n = CAT_ROWS + (uint32_t)g_cat.size();
    memcpy(&t[TB_CAT], g_ib + CAT_VA, CAT_ROWS * 0x20);
    memcpy(&t[TB_CLS], g_ib + CLS_VA, CLS_ROWS * 0x20);
    memcpy(&t[TB_GRP], g_ib + GRP_VA, CLS_ROWS * 8);
    std::vector<std::string> clsNames;
    for (uint32_t i = 0; i < CLS_ROWS; i++) clsNames.push_back(*(const char**)(g_ib + CLS_VA + i * 0x20));
    uint32_t alias = TB_ALIAS, menuRows = 0;
    uint64_t itemPtr = 0, itemLen = 0, boxPtr = 0;
    std::vector<size_t> boxK;
    g_kitBoxes = 0; g_kitTow.clear(); g_kitAtt.clear();
    const uint32_t clsCap = std::min<uint32_t>((TB_GRP - TB_CLS) / 0x20, kCatTotalMax), aliasEnd = TB_CLS - 0x80;   // a zero entry ends the aliases
    for (size_t k = 0; k < g_cat.size(); k++) {
        auto& e = g_cat[k];
        auto nm = put(e.name), dp = put(e.display), lw = put(lower(e.display));
        uint64_t row[4] = { nm.first, dp.first, lw.first, e.type == "attachment" ? 0x101ull : e.type == "towed" ? 0x102ull : 0x100ull };
        memcpy(&t[TB_CAT + (CAT_ROWS + k) * 0x20], row, 0x20);
        if (!e.cls.empty() && alias + 0x80 <= aliasEnd) {
            auto cl = put(e.cls), kd = put(e.kind), ca = put(e.carried);
            uint64_t a[16] = { nm.first, nm.second, 0, 0, cl.first, cl.second, 0, 0, kd.first, kd.second, 0, 0, ca.first, ca.second, 0, 0 };
            memcpy(&t[alias], a, 0x80); alias += 0x80;
        }
        auto ci = std::find(clsNames.begin(), clsNames.end(), e.cls);
        if (e.type == "machine" && ci != clsNames.end() && CLS_ROWS + menuRows < clsCap) {
            size_t c = ci - clsNames.begin();
            auto nm2 = put(e.name), lb = put(lower(e.display));
            uint64_t r[4] = { nm2.first, lb.first, *(uint64_t*)&t[TB_CLS + c * 0x20 + 0x10], *(uint64_t*)&t[TB_CLS + c * 0x20 + 0x18] };
            memcpy(&t[TB_CLS + (CLS_ROWS + menuRows) * 0x20], r, 0x20);
            uint64_t g = e.group.empty() ? *(uint64_t*)&t[TB_GRP + c * 8] : put(e.group).first;
            memcpy(&t[TB_GRP + (CLS_ROWS + menuRows) * 8], &g, 8);
            menuRows++;
        }
        if (!itemPtr && e.type == "machine" && e.cls == "hooklift") { itemPtr = nm.first; itemLen = nm.second; }
        if (e.type == "towed" && !e.trailer.empty()) {
            // (the stock tipping trailer, class "trailer", is no spawnable kind until ship.toml lists it: a mod with
            // such a row adds trailer = ["trailer"] there, as mods/heavy_haul does)
            if (e.name.size() <= 8 && !e.cls.empty() && e.cls.size() <= 15) g_kitTow.push_back({ (const char*)nm.first, e.name, e.cls });
            else Log("kit mod %s: trailer %s: the F6 menu spawns trailers whose row name has at most 8 characters", e.mod.c_str(), e.name.c_str());
        }
        if (e.type == "attachment" && !e.cls.empty() && e.cls != e.name) {
            g_kitAtt.push_back({ e.name, e.cls });
        }
        if (e.loose) {
            if (g_kitBoxes == (int)std::size(g_kitBox)) { Log("kit mod %s: loose box %s: too many loose boxes", e.mod.c_str(), e.name.c_str()); continue; }
            std::string pre = e.boxPrefix;               // the kit's spawn code writes exactly 8 characters before the tick
            if (pre.size() != 8) {
                std::string s = e.name.rfind("tipper_", 0) == 0 ? e.name.substr(7) : e.name;
                pre = (s + "____").substr(0, 4) + "box_";
            }
            KitBox& b = g_kitBox[g_kitBoxes];
            memcpy(b.token, pre.data(), 4); memcpy(&b.prefix, pre.data(), 8);
            b.row = (const char*)nm.first; b.len = (uint32_t)nm.second;
            boxK.push_back(k); g_kitBoxes++;
            if (!boxPtr) boxPtr = nm.first;
        }
    }
    if (full) { VirtualFree(X, 0, MEM_RELEASE); Log("kit: the catalog's names do not fit: engine changes NOT applied"); return nullptr; }

    // ---- loose boxes: the box spawner picks the box file in KitPickBox (kit_thunks.asm); the F6 menu's order()
    // hands a box row to KitSpawnLooseBox (kit_bring.cpp), which spawns it as <prefix><tick> next to you
    auto find = [&](uint32_t from, uint32_t to, const char* hex) -> uint32_t {   // the one place holding these bytes, or 0
        auto pat = Hex(hex);
        uint32_t at = 0; int cnt = 0;
        for (uint32_t i = from; i + pat.size() <= to; i++)
            if (!memcmp(&d[i], pat.data(), pat.size())) { at = i; cnt++; }
        return cnt == 1 ? at : 0;
    };
    uint32_t pfx = find(O_BOX, O_BOX + sizeof B_BOX, "48b877393030626f785f"),      // spawnbox: mov rax, "w900box_"
             ord = find(O_MENU, O_MENU + sizeof B_MENU, "488b01483b05");          // order: mov rax,[rcx]; cmp rax,[rip+BOXNAME]
    bool boxesOk = pfx && ord && d[ord + 10] == 0x0F && d[ord + 11] == 0x84;          // je SPAWNBOX
    uint32_t capAt = 0; uint8_t* capStub = nullptr;
    bool bringOk = false; uint8_t* nearAt = nullptr; uint8_t* areaAt = nullptr;
    uint8_t* stubs = X + kDtvarSize;                     // 14-byte jumps to the thunks in this DLL
    auto absJmp = [](uint8_t* at, void* to) { at[0] = 0xFF; at[1] = 0x25; memset(at + 2, 0, 4); uint64_t a = (uint64_t)to; memcpy(at + 6, &a, 8); };
    absJmp(stubs, (void*)&KitTipThunk);
    absJmp(stubs + 0x10, (void*)&KitOrderThunk);
    g_kitTipBack = (uint64_t)(g_ib + TIPCAVE_SITE + 7);
    if (boxesOk) {
        g_kitOrderBack = (uint64_t)X + ord + 16;
        d[ord + 3] = 0xE9; *(int32_t*)&d[ord + 4] = (int32_t)((stubs + 0x10) - (X + ord + 8));
        memset(&d[ord + 8], 0x90, 8);
        for (int b = 0; b < g_kitBoxes; b++)
            Log("kit: loose box %s spawns as %.8s<tick>; boxes named *%.4s* load machines/%s.toml", g_cat[boxK[b]].name.c_str(),
                (const char*)&g_kitBox[b].prefix, g_kitBox[b].token, g_cat[boxK[b]].name.c_str());
        // The game refuses a new container when the site has 16 or more (0xFF73F0: "this site has no room for
        // another bucket"); a site can hold more (a save loads them; those past 16 hold no dirt). An F6 loose box
        // skips that check: KitSpawnLooseBox sets a byte around its spawn, and the check's stub lets the
        // spawn through while it is set. Every other spawn keeps the game's limit.
        const uint32_t kCap = 0x101AA80, kCapRefuse = 0x101AA86, kCapOk = 0x101AAB0;
        if (BytesAre(kCap, "4883f80f762a")) {
            uint8_t* c = stubs + 0xC0;
            uint8_t* flag = stubs + 0x110;
            *flag = 0;
            static const uint8_t cap[] = {
                0x80, 0x3D, 0, 0, 0, 0, 0x00,             //   cmp byte [rip + flag], 0
                0x75, 0x0B,                               //   jne ok           an F6 loose box: let it through
                0x48, 0x83, 0xF8, 0x0F,                   //   cmp rax, 15      (the game's check)
                0x76, 0x05,                               //   jbe ok
                0xE9, 0, 0, 0, 0,                         //   jmp refuse
                0xE9, 0, 0, 0, 0 };                       // ok: jmp allowed
            memcpy(c, cap, sizeof cap);
            *(int32_t*)(c + 2) = (int32_t)(flag - (c + 7));
            *(int32_t*)(c + 16) = (int32_t)((g_ib + kCapRefuse) - (c + 20));
            *(int32_t*)(c + 21) = (int32_t)((g_ib + kCapOk) - (c + 25));
            g_kitLooseFlag = (uint64_t)flag;
            capAt = kCap; capStub = c;
            // mod_configs\mod_loader.ini "no machine limit" (default true): the byte stays set, every spawn goes through
            std::string lim = cfg::Get("mod_loader", "no machine limit");
            for (auto& ch : lim) ch = (char)tolower((unsigned char)ch);
            bool noLimit = !(lim == "false" || lim == "0" || lim == "no" || lim == "off");
            *flag = noLimit ? 1 : 0;
            if (noLimit) Log("kit: no machine limit: a site takes any number of machines (past the game's 16 buckets, beds and hoppers they hold no dirt)");
            else Log("kit: the game's limit of 16 buckets, beds and hoppers stays (mod_loader.ini); F6 loose boxes may go past it");
        } else {
            static uint8_t dummy;
            g_kitLooseFlag = (uint64_t)&dummy;
            Log("kit: the game's container check is not what was expected: F6 loose boxes keep the 16-container limit");
        }
        // Where F6 things go (kit_bring.cpp): loose boxes and "Bring to me" machines at the nearest free, flat, dry
        // spot around you, on foot or seated. On foot the game's own bring does it once the place picker 0xCB98E0
        // skips the forward station (its call of 0xCC78A0) and the site's delivery area (cmp [rsi+0x5CB0]; jne)
        // while the byte at stubs+0x111 is set; KitBeforeOrder sets it for an F6 order.
        uint8_t* bflag = stubs + 0x111;
        *bflag = 0;
        bringOk = kit::bring::Init(g_ib, bflag, Log);
        const uint32_t kNearStation = 0xCD83D2, kStationFn = 0xCC78A0, kArea = 0xCD8438, kAreaNo = 0xCD8445, kAreaYes = 0xCD8530;
        if (bringOk && Call5Is(kNearStation, kStationFn) && BytesAre(kArea, "80beb05c0000000f85eb000000")) {
            uint8_t* c = stubs + 0xE0;
            static const uint8_t st[] = {
                0x80, 0x3D, 0, 0, 0, 0, 0x00,             //   cmp byte [rip + flag], 0
                0x75, 0x05,                               //   jne no           an F6 bring: no station
                0xE9, 0, 0, 0, 0,                         //   jmp kStationFn   (the station near you, or 0)
                0x31, 0xC0,                               // no: xor eax, eax
                0xC3 };                                   //   ret
            memcpy(c, st, sizeof st);
            *(int32_t*)(c + 2) = (int32_t)(bflag - (c + 7));
            *(int32_t*)(c + 10) = (int32_t)((g_ib + kStationFn) - (c + 14));
            uint8_t* a = stubs + 0x120;
            static const uint8_t ar[] = {
                0x80, 0x3D, 0, 0, 0, 0, 0x00,             //   cmp byte [rip + flag], 0
                0x75, 0x09,                               //   jne near         an F6 bring: no delivery area
                0x80, 0xBE, 0xB0, 0x5C, 0x00, 0x00, 0x00, //   cmp byte [rsi + 0x5CB0], 0   (the game's check)
                0x75, 0x05,                               //   jne area
                0xE9, 0, 0, 0, 0,                         // near: jmp kAreaNo (the ring search around you)
                0xE9, 0, 0, 0, 0 };                       // area: jmp kAreaYes
            memcpy(a, ar, sizeof ar);
            *(int32_t*)(a + 2) = (int32_t)(bflag - (a + 7));
            *(int32_t*)(a + 19) = (int32_t)((g_ib + kAreaNo) - (a + 23));
            *(int32_t*)(a + 24) = (int32_t)((g_ib + kAreaYes) - (a + 28));
            nearAt = c; areaAt = a;
            Log("kit: F6 \"Bring to me\" puts machines and loose boxes at the nearest free spot around you, also while you drive");
        } else if (bringOk) {
            Log("kit: F6 \"Bring to me\" on foot keeps the game's place (the station's side when you are near it): its place picker is not what was expected");
        }
        if (!bringOk) {
            for (auto k : boxK) { uint64_t none = 0; memcpy(&t[TB_CAT + (CAT_ROWS + k) * 0x20 + 0x18], &none, 8); }   // off the F6 menu
            if (g_kitBoxes) Log("kit: the game's spawn and put-down code is not what was expected: loose boxes are left off the F6 menu");
            boxPtr = 0;
        }
    } else if (g_kitBoxes) {
        for (auto k : boxK) { uint64_t none = 0; memcpy(&t[TB_CAT + (CAT_ROWS + k) * 0x20 + 0x18], &none, 8); }   // off the F6 menu
        Log("kit: the menu's box code is not what was expected: loose boxes are left off the F6 menu");
        boxPtr = 0;
    }
    // ---- the W900 and the stock hooklift never share anything. The kit's W900 code runs inside the hooklift
    // class's own routines (ram pose: PINFIX + the W900 stub; body paint: paintdraw) and told the W900 by data:
    // [arm] ram_base.x == 0 (PINFIX) and the low byte of ram_base.z == 0x5A (the stub). Here it is told by
    // identity instead: the machine's spec (+0xD90) must be the W900's own spec object, the one the loader keeps
    // in the kit's per-variant slot for "hooklift_w900" (claimed here, so its place is known). A stock hooklift's
    // spec lives in the site's own slot (site+0x14E90), so it can never be that object, whatever its toml says.
    bool w900 = false;
    for (auto& e : g_cat) w900 |= e.cls == "hooklift" && e.kind == "w900";
    uint32_t vtab = 0;                                   // the per-variant table: lea rdi, [rip+table] in the slot stub
    if (d[0x4F] == 0x48 && d[0x50] == 0x8D && d[0x51] == 0x3D) vtab = 0x56 + *(int32_t*)&d[0x52];
    // On 9b728dc85f75 the hooklift's ram and paint routines changed (frames, registers): the kit's W900 code was
    // ported in kit_dec2.h (part array from the host's [rsp+0x30], name at [rsp+0x80], r13 -> r11, paint index r15,
    // machine/spec/box fields moved; see port_tools/README.txt)
    bool idOk = vtab && vtab + 16 * 0x18 <= O_MENUDATA && !*(uint64_t*)&d[vtab];
    uint64_t w900Spec = (uint64_t)(stubs + 0x100);       // a zero qword: no spec is ever equal to it
    if (idOk && w900) {
        uint64_t h = 0xcbf29ce484222325ull;              // FNV-1a 64 of the resolved name, as the slot stub hashes it
        for (char c : std::string("hooklift_w900")) { h ^= (uint8_t)c; h *= 0x100000001b3ull; }
        *(uint64_t*)&d[vtab] = h;                        // entry 0: key, then the spec's shared_ptr (+8)
        w900Spec = (uint64_t)X + vtab + 8;
    }
    *(uint64_t*)(stubs + 0x100) = 0;
    {
        uint32_t tag = find(0x3000, 0x3200, "80ba980400005a0f85");    // W900 stub: cmp byte [rdx+0x498], 0x5A; jne out
        uint32_t pin = (d[0x97] == 0x83 && d[0x98] == 0xB8 && d[0x9E] == 0x75) ? 0x9E : 0;  // PINFIX: cmp [rax+0x490], 0; jne
        uint32_t paint = find(O_MENU, O_MENU + sizeof B_MENU, "41837818ff74");             // paintdraw: cmp [r8+0x18], -1; je
        idOk = idOk && tag && pin && paint;
        if (idOk) {
            // cmp rdx, [rip + W900 spec]   (7 bytes, as the cmp it replaces; the jne after it stays)
            d[tag] = 0x48; d[tag + 1] = 0x3B; d[tag + 2] = 0x15;
            *(int32_t*)&d[tag + 3] = (int32_t)((int64_t)w900Spec - (int64_t)((uint64_t)X + tag + 7));
            // PINFIX (a pin for hooklifts with ram_base.x == 0) fits no machine now (stock and W900 both have
            // x = 0.22): it is skipped for every hooklift
            d[pin] = 0xEB;
            // paintdraw: a part is painted only on the W900 (call a check that leaves ZF set = skip)
            static const uint8_t chk[] = {
                0x41, 0x83, 0x78, 0x18, 0xFF,             //   cmp dword [r8+0x18], -1   no paint area: skip
                0x74, 0x18,                               //   je done
                0x50,                                     //   push rax
                0x48, 0x8B, 0x85, 0xB0, 0x0D, 0x00, 0x00, //   mov rax, [rbp+0xDB0]      the machine's spec
                0x48, 0x3B, 0x05, 0, 0, 0, 0,             //   cmp rax, [rip + W900 spec]
                0x58,                                     //   pop rax
                0x75, 0x04,                               //   jne not
                0x48, 0x85, 0xE4,                         //   test rsp, rsp             ZF = 0: paint
                0xC3,                                     //   ret
                0x39, 0xC0,                               // not: cmp eax, eax           ZF = 1: skip
                0xC3 };                                   // done: ret
            uint8_t* c = stubs + 0x80;
            memcpy(c, chk, sizeof chk);
            *(int32_t*)(c + 18) = (int32_t)((int64_t)w900Spec - (int64_t)(c + 22));
            d[paint] = 0xE8; *(int32_t*)&d[paint + 1] = (int32_t)(c - (X + paint + 5));
            Log("kit: W900 code runs only for the W900's own spec%s; the stock hooklift and its boxes are never touched",
                w900 ? "" : " (no W900 mod: it runs for nothing)");
        }
    }
    if (!idOk) {                                         // cannot make sure: leave the W900 parts out entirely
        for (auto& e : g_cat)
            if (e.cls == "hooklift" && e.kind == "w900") Log("kit: the W900 code could not be tied to the W900: W900 ram and paint code off");
    }

    uint64_t md[5] = { itemPtr, itemLen, (uint64_t)T + TB_CAT, n, boxPtr };
    memcpy(&d[O_MENUDATA], md, sizeof md);
    // the kit's code finds the aliases with lea r64, [rip + O_ALIAS_TAB]: those now point at the block's aliases
    for (uint32_t at : aliasLeas) *(int32_t*)&d[at + 3] = Rel(X + at + 7, T + TB_ALIAS);
    memcpy(X, d.data(), d.size());
    memcpy(T, t.data(), t.size());
    FlushInstructionCache(GetCurrentProcess(), X, kDtvarSize);
    FlushInstructionCache(GetCurrentProcess(), T, kTabSize);

    // ---- the game's code: jumps into the kit's code, bounds raised for the longer catalog
    Writer w;
    {
        uint8_t blk[PATCH_LEN]; memset(blk, 0xCC, sizeof blk);
        memcpy(blk, NEW_RESOLVER, sizeof NEW_RESOLVER);
        memcpy(blk + (STUB_VA - RESOLVER_VA), STUB, sizeof STUB);
        w.Put(RESOLVER_VA, blk, sizeof blk);
    }
    for (auto va : LOADER_CALLS) w.Call(va, g_ib + STUB_VA);
    for (auto& [b, nw] : bps) { w.Put((uint32_t)(b.va - 0x140000000ull), nw.data(), nw.size()); Log("kit mod %s: exe patch at 0x%llx", b.mod.c_str(), (unsigned long long)b.va); }
    if (idOk) w.Call(W900_CALL_VA, X + O_PINFIX);            // the W900's ram code (W900 only, see above)
    for (auto va : VSLOT_CALLS) w.Call(va, X);
    for (auto [at, plus] : catRefs) w.Disp(at, at + 4, T + TB_CAT + plus);
    for (auto va : CAT_END_REFS) w.Disp(va + 3, va + 7, T + TB_CAT + 0x500);
    for (auto at : catCmp) { uint8_t v = (uint8_t)n; w.Put(at, &v, 1); }
    for (auto at : catEnd) { uint32_t v = n * 0x20; w.Put(at, &v, 4); }
    // the forward station's board: every row, not the stock 40 (kit_board.cpp; code at stubs+0x800)
    const bool boardAll = kit::board::Patch(g_ib, T + TB_CAT, n, X + kDtvarSize + 0x800, Log);
    w.Jmp(ALIAS_SITE, X + O_ALIAS2, 8);                 // the kit's alias2 (saved <name>_N keep their kind) then alias
    w.Jmp(ALIASB_SITE, X + O_ALIASB, 3);
    w.Jmp(LOOK_SITE, X + O_LOOK, 2);
    w.Call(EDTICK_SITE, X + O_EDTICK);
    for (auto va : CLS_REFS) w.Disp(va + 3, va + 7, T + TB_CLS);
    for (auto va : GRP_REFS) w.Disp(va + 3, va + 7, T + TB_GRP);
    for (auto va : CLS_CMP) { uint8_t v = (uint8_t)(CLS_ROWS + menuRows); w.Put(va + 3, &v, 1); }
    if (capAt) w.Jmp(capAt, capStub, 1);               // the 16-container check: F6 loose boxes pass
    if (nearAt) {                                        // the bring's place picker: F6 orders skip station and area
        w.Call(0xCD83D2, nearAt);                        // kNearStation
        w.Jmp(0xCD8438, areaAt, 8);                      // kArea
    }
    // a mod variant's machine is its mod row (dozer_large), not its class (dozer), wherever the game asks whose it is
    // (find yours, send back, the owned list when you drive it, the board's "on the site"): kit_bring.cpp KitRowOf.
    // Left alone: the saves, the network, and the board's Equip (it compares with "excavator": the CTL needs it).
    {
        std::vector<const char*> rows;
        for (auto& e : g_cat) if (!e.loose && !e.cls.empty() && e.name != e.cls) rows.push_back(e.name.c_str());
        static const uint32_t kRowCalls[] = {
            0xCCE226, 0xCCAA41,                          // find yours (0xCCDF30), and its path past 40 rows (0xCCA5D0)
            0xCCAB40, 0xCCD47E,                          // is this row in the owned list
            0xCD4945, 0xCD503B,                          // you use a machine: its row goes in the owned list
            0x1040491,                                   // send back
            0xED97F5, 0xED9839,                          // "not yours" on the site
            0x12EEAC9 };                                 // the board: on the site
        int done = 0, want = 0;
        if (!rows.empty() && bringOk && kit::bring::SetModRows(g_ib, rows.data(), rows.size())) {
            absJmp(stubs + 0x480, (void*)&KitRowOf);
            for (uint32_t c : kRowCalls) { want++; if (Call5Is(c, 0xCC9E10)) { w.Call(c, stubs + 0x480); done++; } }
        }
        // two more of the game's lookups read the row inline, not through 0xCC9E10: 0xCCD7F0 (the board's "one of this
        // row on the site", site in rbp) and 0xCD1300 ("any of this row on the site", site in rsi). Both do
        //   mov rax, [site + 0x14EF8]; mov rax, [rax + r14]            (r14 = machine * 8)     11 bytes
        //   ... and for the machines of site+0x119F8 the same + add rax, 0x190                 17 bytes
        // Each becomes a call to a stub that keeps every register but rax (ymm0-15 too: the loops hold vectors)
        // and returns KitRowOf(site, r14 / 8), which answers both cases. Without it a stock tile (Crawler dozer)
        // counts a mod variant (Large dozer) on the site as its own: "every one on the site in use".
        if (done == want && want) {
            struct Inline { uint32_t at; const char* hex; int len; };
            static const Inline kA[] = { { 0xCCDB8C, "488b85f84e01004a8b0430", 11 }, { 0xCCDDA2, "488b85f84e01004a8b0430480590010000", 17 } };
            static const Inline kB[] = { { 0xCD193D, "488b86f84e01004a8b0430", 11 }, { 0xCD197E, "488b86f84e01004a8b0430480590010000", 17 } };
            auto stub = [&](uint8_t* s, bool siteRsi) -> size_t {
                size_t k = 0;
                auto b = [&](std::initializer_list<uint8_t> v) { for (uint8_t x : v) s[k++] = x; };
                auto ymm = [&](int r, bool load) {               // vmovdqu [rsp + 0x20 + r*32], ymm r   (or back)
                    b({ 0xC5, (uint8_t)(r < 8 ? 0xFE : 0x7E), (uint8_t)(load ? 0x6F : 0x7F), (uint8_t)(0x84 | ((r & 7) << 3)), 0x24 });
                    int32_t d = 0x20 + r * 32; memcpy(s + k, &d, 4); k += 4;
                };
                b({ 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53 });  // push rcx rdx r8 r9 r10 r11
                b({ 0x48, 0x81, 0xEC, 0x28, 0x02, 0x00, 0x00 });                    // sub rsp, 0x228 (16-aligned)
                for (int r = 0; r < 16; r++) ymm(r, false);
                if (siteRsi) b({ 0x48, 0x89, 0xF1 }); else b({ 0x48, 0x89, 0xE9 });  // mov rcx, rsi | rbp
                b({ 0x4C, 0x89, 0xF2, 0x48, 0xC1, 0xEA, 0x03 });                    // mov rdx, r14; shr rdx, 3
                b({ 0x48, 0xB8 }); uint64_t f = (uint64_t)&KitRowOf; memcpy(s + k, &f, 8); k += 8;   // mov rax, KitRowOf
                b({ 0xFF, 0xD0 });                                                  // call rax
                for (int r = 0; r < 16; r++) ymm(r, true);
                b({ 0x48, 0x81, 0xC4, 0x28, 0x02, 0x00, 0x00 });                    // add rsp, 0x228
                b({ 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0xC3 });  // pop ... ; ret
                return k;
            };
            int inl = 0;
            auto put = [&](const Inline* v, uint8_t* s, bool siteRsi) {
                for (int j = 0; j < 2; j++) if (!BytesAre(v[j].at, v[j].hex)) return;
                if (stub(s, siteRsi) > 0x180) return;
                for (int j = 0; j < 2; j++) {
                    uint8_t c[17]; memset(c, 0x90, sizeof c); c[0] = 0xE8;
                    *(int32_t*)(c + 1) = Rel(g_ib + v[j].at + 5, s);
                    w.Put(v[j].at, c, (size_t)v[j].len); inl++;
                }
            };
            put(kA, stubs + 0x500, false);
            put(kB, stubs + 0x680, true);
            done += inl; want += 4;
        }
        if (want) Log("kit: mods' machines count as their own rows (yours, send back, the board): %d of %d calls", done, want);
        else if (!rows.empty()) Log("kit: the game's machine-row code is not what was expected: mods' machines count as their base class");
    }
    w.Jmp(TIPCAVE_SITE, X + kDtvarSize, 2);             // the box file: KitPickBox
    // mods' trailers and attachments ordered by the game itself (the shop, the board's bring out...): KitSpawnFix sees
    // every spawn request first.
    // The spawn's first 6 bytes (push r15; push r14; push r13) jump to a stub at stubs+0x4C0 that calls it with the
    // request (r8), keeping rcx, rdx, r8, r9, then does those pushes and goes on at +6.
    if (!g_kitTow.empty() || !g_kitAtt.empty()) {
        constexpr uint32_t kSpawn = 0x102DDD0;
        if (BytesAre(kSpawn, "41574156415541545557565348")) {
            g_spawnLog = Log;
            constexpr uint32_t kAssign = 0x1AFCCD0;            // std::string::_M_assign
            if (BytesAre(kAssign, "534883ec404989c94989d24839d1742f")) g_strAssign = (KitAssignFn)(g_ib + kAssign);
            else Log("kit: the game's string assign is not what was expected: a mod's row whose class has more than 15 characters cannot be ordered");
            uint8_t* s = stubs + 0x4C0;
            size_t k = 0;
            auto b = [&](std::initializer_list<uint8_t> v) { for (uint8_t x : v) s[k++] = x; };
            b({ 0x51, 0x52, 0x41, 0x50, 0x41, 0x51 });             // push rcx, rdx, r8, r9
            b({ 0x48, 0x83, 0xEC, 0x28 });                         // sub rsp, 0x28 (16-aligned at the call)
            b({ 0x4C, 0x89, 0xC1 });                               // mov rcx, r8
            b({ 0x48, 0xB8 }); uint64_t f = (uint64_t)&KitSpawnFix; memcpy(s + k, &f, 8); k += 8;   // mov rax, KitSpawnFix
            b({ 0xFF, 0xD0 });                                     // call rax
            b({ 0x48, 0x83, 0xC4, 0x28 });                         // add rsp, 0x28
            b({ 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59 });             // pop r9, r8, rdx, rcx
            b({ 0x41, 0x57, 0x41, 0x56, 0x41, 0x55 });             // push r15, r14, r13 (the bytes replaced)
            b({ 0xE9 }); int32_t back = Rel(s + k + 4, g_ib + kSpawn + 6); memcpy(s + k, &back, 4); k += 4;
            w.Jmp(kSpawn, s, 1);
            Log("kit: mods' trailers and attachments ordered by the game (the shop, the board's bring out) spawn as their class");
        } else Log("kit: the game's spawn is not what was expected: ordering a mod's trailer or attachment can stop the game");
    }
    // the HT75 tank's water (kit_water.cpp): after the game's springs each tick, the jet parts in the box's
    // draw, the gauge in the HUD's ImGui frame. Only with a mod box named *ht75*.
    bool ht75 = false;
    for (int b = 0; b < g_kitBoxes; b++) ht75 |= !memcmp(g_kitBox[b].token, "ht75", 4);
    const uint32_t kSprings = 0xCB6370, kSpringCalls[] = { 0xEE29E8, 0xEE4DF5 }, kDrawCall = 0x211C34, kDrawItem = 0x2BB3C0;
    // the springs hook also runs the code mods' tick (ml_api.cpp)
    kit::models::Init(g_ib, Log);
    kit::stable::Init(g_ib, Log);
    bool needSprings = ht75 || kit::water::Tanks() || ml::Wants(ML_TICK) || ml::Wants(ML_DRAW_ITEM) || !g_cat.empty();
    bool waterOk = needSprings && Call5Is(kSpringCalls[0], kSprings) && Call5Is(kSpringCalls[1], kSprings) && Call5Is(kDrawCall, kDrawItem) &&
                   kit::water::Init(g_ib, menuOk);
    if (waterOk) {
        absJmp(stubs + 0x20, (void*)&KitSprings);
        absJmp(stubs + 0x30, (void*)&KitDrawItem);
        for (auto at : kSpringCalls) w.Call(at, stubs + 0x20);
        w.Call(kDrawCall, stubs + 0x30);
        ml::SetAvailable(ML_TICK, true);
        if (ht75 || kit::water::Tanks())
            Log("kit: water on: Alt+I fill, Alt+O unload while you drive a hooklift carrying the HT75 tank or a tractor towing a water tanker%s",
                menuOk ? "" : " (no gauge: F6 menu off)");
    } else if (needSprings)
        Log("kit: the game's springs are not what was expected: no water, no tick for code mods");
    // the draw-item routine's entry goes by KitItemSpyThunk: the moving parts of mods' machines (kit_models.cpp) and
    // the draw_item event; its 0x71 bytes (short jumps inside it only, no rip use) move to the stub page and run there
    if (waterOk) {
        const char* kItemBody = "4183f801744a4183f802741cc78280000000000000"
                                "00c5f857c0c5fa118284000000c3";
        if (BytesAre(kDrawItem, kItemBody) && BytesAre(kDrawItem + 0x70, "c3")) {
            memcpy(stubs + 0x320, g_ib + kDrawItem, 0x71);
            g_kitItemOrig = (uint64_t)(stubs + 0x320);
            absJmp(stubs + 0x300, (void*)&KitItemSpyThunk);
            w.Jmp(kDrawItem, stubs + 0x300, 0);
            ml::SetAvailable(ML_DRAW_ITEM, true);
        } else
            Log("kit: the draw-item routine is not what was expected: no moving cab parts on mods' machines, no draw_item");
    }
    if (menuOk) {
        // the loader's own spawner (kit_spawner.cpp) takes the kit's F6 menu's place: the HUD call goes to the game's
        // HUD directly, not through the kit's menu. Without it (the game's ImGui not as expected) the F6 menu stays.
        std::vector<std::string> modOf(n);
        std::vector<std::string> clsOf(n);               // a mod row's kind for the spawner's room check ("-": a loose box)
        for (size_t k = 0; k < g_cat.size(); k++) { modOf[CAT_ROWS + k] = g_cat[k].mod; clsOf[CAT_ROWS + k] = g_cat[k].loose ? "-" : g_cat[k].cls; }
        bool spawner = ord && kit::spawner::Init(g_ib, T + TB_CAT, n, modOf, clsOf, X + ord, Log);
        // the loader on screen (kit_notice.cpp): the main menu's foot line "Dirt Town by ..." is one ImDrawList::AddText
        // call; it goes by KitFooterText, which draws it, the loader's line left of it and the slip at the top
        constexpr uint32_t kFootCall = 0x128FECC, kAddText = 0x18514F0;
        if (spawner && Call5Is(kFootCall, kAddText) && BytesAre(0x128FE12, "488d0d") && kit::notice::Init(g_ib, Log)) {
            absJmp(stubs + 0x4A0, (void*)&KitFooterText);
            w.Call(kFootCall, stubs + 0x4A0);
        } else Log("kit: the main menu's foot line is not what was expected: the loader shows no line or slip there");
        if (spawner || waterOk || bringOk) {             // the spawner, the gauge, kit_bring.cpp's deliveries made while seated
            g_kitHudNext = (uint64_t)(spawner ? g_ib + MENU_HUD : X + O_MENU);
            absJmp(stubs + 0x40, (void*)&KitHudThunk);
            w.Call(MENU_SITE, stubs + 0x40);
            // the HUD call is skipped while the game's debug overlay is off (settings: debug_overlay = false); the call
            // after it (0xCC1800, both ways) brings the spawner, code mods' windows and the slips then
            constexpr uint32_t kLateSite = 0x7CA696, kLateFn = 0xCC1800;
            if (Call5Is(kLateSite, kLateFn) && BytesAre(kLateSite - 6, "4889da4889e9")) {
                g_kitLateNext = (uint64_t)(g_ib + kLateFn);
                absJmp(stubs + 0x3C0, (void*)&KitHudLateThunk);   // past the draw-item copy at 0x320..0x391
                w.Call(kLateSite, stubs + 0x3C0);
            } else Log("kit: the call after the HUD is not what was expected: the spawner needs the debug overlay on");
            // the cab_screen and camera events: the render lambda's call of the cab screen draw and the main loop's call
            // of the camera update go by the loader (kit_models.cpp)
            if (spawner && (ml::Wants(ML_CAB_SCREEN) || ml::Wants(ML_CAMERA))) {
                constexpr uint32_t kCabCall = 0x796A2A, kCabDraw = 0x122B9D0, kCamCall = 0x7C9336, kCamFn = 0x7A1160;
                if (Call5Is(kCabCall, kCabDraw) && Call5Is(kCamCall, kCamFn) && BytesAre(0x122B88B, "48894310") && BytesAre(0x122B91D, "48894308")) {
                    kit::models::SetCab(g_ib + kCabDraw, g_ib + kCamFn);
                    absJmp(stubs + 0x3E0, (void*)&KitCabScreenCall);
                    absJmp(stubs + 0x3F0, (void*)&KitCabCamCall);
                    w.Call(kCabCall, stubs + 0x3E0);
                    w.Call(kCamCall, stubs + 0x3F0);
                    ml::SetAvailable(ML_CAB_SCREEN, true);
                    ml::SetAvailable(ML_CAMERA, true);
                } else Log("kit: the game's cab screen code is not what was expected: no cab_screen / camera events");
            }
            ml::SetAvailable(ML_FRAME, spawner);
        } else
            w.Call(MENU_SITE, X + O_MENU);
        // the mouse check goes by KitMouseThunk (the spawner and code mods' windows free the mouse) to the kit's own
        g_kitMouseNext = (uint64_t)(X + O_MOUSE);
        absJmp(stubs + 0x290, (void*)&KitMouseThunk);
        w.Jmp(MOUSE_SITE, stubs + 0x290, 3);
        if (itemPtr && idOk) w.Call(PAINT_SITE, X + O_PAINT);
    }
    // ---- our own trailers (kit_models.cpp)
    if (kit::models::Trailers()) {                        // the trailer factory's call of the trailer's init
        const uint32_t kInitCall = 0xEFBDE8, kInit = 0x411710, kFactory = 0xEFB3C0, kKeepName = 0xEFB41D;
        if (Call5Is(kInitCall, kInit) && BytesAre(kFactory, "4157415641554154555756534881ec68060000") && BytesAre(kKeepName, "4c898424c0060000")) {
            g_kitTrailerBack = (uint64_t)(g_ib + kInit);
            absJmp(stubs + 0x200, (void*)&KitTrailerThunk);
            w.Call(kInitCall, stubs + 0x200);
            Log("kit: %d trailer(s) of mods get their own spec (by name: <row> or <row>_N)", kit::models::Trailers());
        } else
            Log("kit: the trailer factory is not what was expected: trailers of mods are built as their stock class");
    }
    // the trailer draw's call of the draw-item routine: the tanker's jets, the trailer_item event
    const uint32_t kTrailerVt = 0x1D7F970, kMaskSlot = kTrailerVt + 29 * 8, kMask = 0x407DA0;
    if (kit::water::Tanks() || ml::Wants(ML_TRAILER_ITEM)) {
        const uint32_t kTrailerDraw = 0x409D9C;
        if (Call5Is(kTrailerDraw, kDrawItem) && BytesAre(kTrailerDraw - 0x0C, "664489737a410f95c0c5f877")) {
            absJmp(stubs + 0x220, (void*)&KitTrailerDraw);
            w.Call(kTrailerDraw, stubs + 0x220);
            ml::SetAvailable(ML_TRAILER_ITEM, true);
        } else
            Log("kit: the trailer's draw is not what was expected: no tanker jets, no trailer_item");
    }
    // the physics step: physics_step (load straps add and remove Jolt constraints just before it)
    if (ml::Wants(ML_PHYSICS_STEP) || kit::stable::Count()) {
        const uint32_t kStepCall = 0x3065E8, kStep = 0x1745780;
        if (Call5Is(kStepCall, kStep) && BytesAre(kStepCall - 0x15, "c5f810ce4c8b4828488b4838488b40304889442420") &&
            BytesAre(kStep, "4157b8e84200004156415541")) {
            g_kitStepNext = (uint64_t)(g_ib + kStep);
            absJmp(stubs + 0x2C0, (void*)&KitStepThunk);
            w.Call(kStepCall, stubs + 0x2C0);
            ml::SetAvailable(ML_PHYSICS_STEP, true);
        } else
            Log("kit: the physics step is not what was expected: no physics_step");
    }
    // the trailer's soil mask (vtable slot 29): trailer_mask
    if (ml::Wants(ML_TRAILER_MASK)) {
        if (*(uint64_t*)(g_ib + kMaskSlot) == (uint64_t)(g_ib + kMask) && BytesAre(kMask, "48c7c0ffffffff4989c8")) {
            kit::models::SetMask(g_ib + kMask);
            uint64_t to = (uint64_t)&KitTrailerMask;
            w.Put(kMaskSlot, &to, 8);
            ml::SetAvailable(ML_TRAILER_MASK, true);
        } else
            Log("kit: the trailer's soil mask is not what was expected: no trailer_mask");
    }
    // the machine panel (HUD lambda in 0x1286350): after its DIFF row it frees that row's hint vector at 0x128C4B9;
    // machine_panel goes in there, so mods add rows with the panel's own row routine 0x1282C10 (key hints from
    // 0x127F050 / 0x127F410)
    if (ml::Wants(ML_MACHINE_PANEL)) {
        const uint32_t kHudRows = 0x12BE751;
        if (Call5Is(kHudRows, 0x12B15E0) && BytesAre(kHudRows - 3, "4c89e9") && BytesAre(0x12BE70E, "488d0d") &&
            BytesAre(0x12B4E50, "415741564155415455575653") && BytesAre(0x12B1650, "415741564155415455575653") &&
            BytesAre(0x12B15E0, "5756534883ec20488b710848")) {
            g_kitVecFree = (uint64_t)(g_ib + 0x12B15E0);
            absJmp(stubs + 0x240, (void*)&KitHudRowsThunk);
            w.Call(kHudRows, stubs + 0x240);
            ml::SetAvailable(ML_MACHINE_PANEL, true);
        } else
            Log("kit: the machine panel is not what was expected: no machine_panel");
    }
    // dump-only hook trucks (catalog dump_only = true; kit_models.cpp): the hook truck's update (vtable 0x1D802C0
    // slot 3) goes by kit::models::HookliftUpdate, which pins their lock; the panel's hook-truck rows (three calls of
    // the row routine) go by a stub at stubs+0x400 that keeps rbx (the HUD lambda's captures, qword at stubs+0x418)
    if (kit::models::DumpOnly()) {
        const uint32_t kHlSlot = 0x1D802D8, kHlUpdate = 0x235490, kArmRows[] = { 0x12BFA0B, 0x12BFC53, 0x12BFD54 };
        bool upd = *(uint64_t*)(g_ib + kHlSlot) == (uint64_t)(g_ib + kHlUpdate) &&
                   BytesAre(kHlUpdate, "4157415641554154555756534881ecb8010000") &&
                   BytesAre(0x235592, "80bb710f000000") && BytesAre(0x235D9A, "888b700f0000");
        if (upd) {
            kit::models::SetHookliftUpdate(g_ib + kHlUpdate);
            uint64_t to = (uint64_t)&kit::models::HookliftUpdate;
            w.Put(kHlSlot, &to, 8);
        }
        bool rows = BytesAre(0x12B4E50, "415741564155415455575653") && BytesAre(0x12BF9A4, "488b83b0010000") &&
                    BytesAre(0x12BFBD1, "488b83b0010000") && BytesAre(0x12BFD0B, "488b83b0010000") &&
                    BytesAre(0x12B1650, "415741564155415455575653") && BytesAre(0x12B15E0, "5756534883ec20488b710848");
        for (uint32_t c : kArmRows) rows = rows && Call5Is(c, 0x12B4E50);
        if (rows) {
            uint8_t* s = stubs + 0x400;
            s[0] = 0x48; s[1] = 0x89; s[2] = 0x1D; int32_t d = 0x18 - 7; memcpy(s + 3, &d, 4);   // mov [rip+slot], rbx
            absJmp(s + 7, (void*)&kit::models::ArmRow);                                        // jmp ArmRow
            memset(s + 0x18, 0, 8);
            kit::models::SetArmRows((uint64_t*)(s + 0x18));
            for (uint32_t c : kArmRows) w.Call(c, s);
        }
        Log("kit: dump-only hook trucks (%d row%s): %s, %s", kit::models::DumpOnly(), kit::models::DumpOnly() == 1 ? "" : "s",
            upd ? "their body only tips (lock pinned)" : "the hook truck's update is not what was expected: they work as hook trucks",
            rows ? "BED row on the machine panel" : "the panel keeps the hook truck's rows");
    }
    bool tractorVariant = false;
    for (auto& e : g_cat) tractorVariant |= e.cls == "tractor" && !e.kind.empty();
    if (tractorVariant) {
        // a spec per tractor variant: the tractor's file loader 0x1969DE0 calls the variant lookup like the 11 loaders
        // the kit routes (mov r12, r8; call lookup), but the kit leaves it out: route it the same way
        const uint32_t kTractorSlot = 0x199E094;
        if (Call5Is(kTractorSlot, RESOLVER_VA) && BytesAre(kTractorSlot - 3, "4d89c4")) {
            w.Call(kTractorSlot, X);
            Log("kit: tractor variants get their own spec");
        } else
            Log("kit: the tractor's file loader is not what was expected: tractor variants share the stock tractor's spec");
        const uint32_t kTractorDraw = 0x3E9DFE, kTransforms = 0x3E9D65;
        if (Call5Is(kTractorDraw, kDrawItem) && BytesAre(kTransforms, "4803842450010000")) {
            absJmp(stubs + 0x210, (void*)&KitTractorDrawThunk);
            w.Call(kTractorDraw, stubs + 0x210);
            Log("kit: tractor models with tandem_fl/fr/rl/rr parts draw them turning with the rear wheels");
        } else
            Log("kit: the tractor's draw is not what was expected: drawn tandem wheels stand still");
    }
    // a catalog row's engine voice (voice = "hauler", kit_models.cpp VoiceFor): 0xA321A0 sets an engine sound
    // record's voice pointer (0xA32326 / 0xA3232E), then calls 0xA278F0 at 0xA32351
    if (kit::models::Voices()) {
        const uint32_t kVoiceCall = 0xA4A891, kVoiceSet = 0xA4A866, kTools = 0xA3FE30;
        if (Call5Is(kVoiceCall, kTools) && BytesAre(kVoiceSet, "488d8406a000000048894330") && BytesAre(kTools, "4155415455575653")) {
            g_kitVoiceNext = (uint64_t)(g_ib + kTools);
            absJmp(stubs + 0x260, (void*)&KitVoiceThunk);
            w.Call(kVoiceCall, stubs + 0x260);
            // and its tuning (voice_turbo, voice_gain, voice_spool): the audio's calls of the engine synth 0xA3B4E0 go
            // through KitSynthThunk
            const uint32_t kSynth = 0xA53A40, kSynthCalls[] = { 0xA571C0, 0xA57354, 0xA57560, 0xA5A358, 0xA5A920, 0xA5AABB };
            bool ok = BytesAre(kSynth, "4157415641554154555756534881ec");
            for (uint32_t c : kSynthCalls) ok = ok && Call5Is(c, kSynth);
            if (ok) {
                g_kitSynthNext = (uint64_t)(g_ib + kSynth);
                absJmp(stubs + 0x270, (void*)&KitSynthThunk);
                for (uint32_t c : kSynthCalls) w.Call(c, stubs + 0x270);
            }
            Log("kit: %d row(s) of mods get another engine's voice%s", kit::models::Voices(), ok ? "" : " (the engine synth is not what was expected: untuned)");
        } else
            Log("kit: the engine sounds are not what was expected: mods' machines keep their class's voice");
    }
    std::string list;
    for (auto& e : g_cat) list += (list.empty() ? "" : ", ") + e.name;
    Log("kit: engine changes in (game 9b728dc85f75, kit code at %p): machine variants, a spec per variant, "
        "catalog %u rows (%zu from mods%s%s), editor spawn list +%u, %s, %d code changes",
        X, n, g_cat.size(), list.empty() ? "" : ": ", list.c_str(), menuRows,
        !menuOk ? "no spawn menu" : kit::spawner::On() ? "spawner on its key" : "the kit's F6 menu", w.n);
    if (!g_cat.empty() && !boardAll)
        Log("kit: mod rows sit after the stock 40, so the forward station's board (40 rows) does not list them; "
            "they spawn from the spawner, the editor and saves");
    return X;
}

// The game build the loader's engine changes are for: the game's own build id (its main menu shows it) and the
// exe's size (public 0.1.x). The builds with the game's own mods have the light hooks instead (kLight below).
static const char kKitGame[] = "9b728dc85f75";

// Another build (most likely the game updated): the mods' machines, the F10 spawner and code mods' events are off,
// and in game nothing says so (players press F10 and see nothing). Once per game build a message box (on a thread
// of its own: the game goes on starting) names the mods that are off and what still works. The exe's SHA-256 goes
// to the log (worked out on a thread of its own: 30 MB).
struct BranchJob { uint64_t size; std::string list; fs::path exe; };
static DWORD WINAPI BranchCheck(LPVOID p) {
    BranchJob* j = (BranchJob*)p;
    std::string sha = mods::Sha256File(j->exe);
    Log("kit: dirttown.exe SHA-256 %s", sha.empty() ? "(not read)" : sha.c_str());
    delete j;
    return 0;
}
static void BranchNotice(uint64_t size) {
    std::vector<std::string> mods;
    for (auto& c : g_cat) if (!c.mod.empty() && std::find(mods.begin(), mods.end(), c.mod) == mods.end()) mods.push_back(c.mod);
    for (auto& c : g_codeMods)                             // code mods' events are engine changes too
        if (std::find(mods.begin(), mods.end(), c) == mods.end()) mods.push_back(c);
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (auto* j = new BranchJob{ size, "", exe }) {
        if (HANDLE h = CreateThread(nullptr, 0, BranchCheck, j, 0, nullptr)) CloseHandle(h); else delete j;
    }
    if (mods.empty()) return;                             // only files and site edits: those work on any build
    std::string list, id = mods::GameId(), num = mods::GameNumber();
    for (size_t i = 0; i < mods.size(); i++) list += (i ? ", " : "") + mods[i];
    std::string game = (num.empty() ? std::string() : num + " ") + (id.empty() ? std::string("unknown build") : id);
    std::string t = "Dirt Town updated (now " + game + "). This mod loader (" + ModLoaderVersion() +
        ") does not know this game build yet, so until a loader update these mods are off:\n\n" + list +
        "\n\nOff with them: their machines from the loader, the F10 spawner, and code mods' in-game parts "
        "(windows, cab screens, camera, tick).\n\n"
        "Still working: vehicle mods in the game's own format (the game loads them itself, see its MODS page), "
        "map mods and file mods.";
    mods::Notice("build:" + std::to_string(size) + ":" + id, t);
    Log("kit: told the player these mods are off on game %s until a loader update: %s", id.empty() ? "(unknown)" : id.c_str(), list.c_str());
}

// ---- the light hooks: a game build with its own mods (format 1, %APPDATA%\Dirt Town\<id>\mods) has every machine a
// mod can add, so the kit's machine changes are not needed there. What code mods still get from the loader: tick,
// frame (their windows, the slips, the cards), draw_item, cab_screen, camera, and the loader's line on the main menu.
struct LightBuild {
    const char* id; uint64_t size;
    uint32_t springs, springCalls[2];                     // the site's springs, called twice a tick: tick
    uint32_t drawItem;                                    // the draw-item routine (its 0x71-byte body runs on the stub page)
    uint32_t hudSite, hudFn, lateSite, lateFn; const char* lateBefore;   // the main loop's HUD call and the call after it
    int siteReg;                                          // where the main loop keeps the site: 0 r15, 1 rdi, 2 r12
    uint32_t mouseSite; const char* mouseBytes; int mouseLen;            // cmp <flag>, [rsp + x]: the mouse for the UI
    uint32_t cabCall, cabDraw, camCall, camFn, cabChk1, cabChk2;
    uint32_t footCall, footLea, addText;                  // the main menu's foot line (AddText) and its lea of the text
    kit::spawner::LightImGui imgui;
    uint32_t siteMachines, siteSeat, sitePlayer, siteWalkers;   // ml API: machine list, driven number, local player, first figure
};
static const LightBuild kLight[] = {
    { "d688fe6ae923", 32177152,
      0xBFBA10, { 0xE394D2, 0xE3BA27 },
      0x2F08D0,
      0x82105A, 0x809800, 0x821AC6, 0xC07960, "4c89fa4c89f1", 0,
      0x81DB30, "3a9c24c0020000", 7,
      0x7FE5FA, 0x1154FB0, 0x82096F, 0x809260, 0x1154E0B, 0x1154E9D,
      0x11A96A2, 0x11A95CF, 0x1755EF0,
      { 0x209E6E8, 0x1B3C2F8, 0x1B3C2F0, 0x209E760, 0x16E11D0, 0x173340E },
      0x15290, 0x1567C, 0x15734, 0x151C0 },
    // game 0.2.0 (staging 2026-12-08): mapped from d688 with port_tools (fnpair/offpair, chk_6567.py)
    { "6567e33bb70c", 32364032,
      0xC17C50, { 0xE90692, 0xE92BE7 },
      0x300E90,
      0x837DF9, 0x820380, 0x838836, 0xC24240, "4889fa4c89f1", 1,
      0x834780, "3a9c24b0020000", 7,
      0x814FAA, 0x11745B0, 0x837726, 0x81FDE0, 0x117440B, 0x117449D,
      0x11CFCE2, 0x11CFC0F, 0x177BAF0,
      { 0x20CC768, 0x1B6A2F8, 0x1B6A2F0, 0x20CC7E0, 0x1706DD0, 0x175900E },
      0x158A0, 0x15C8C, 0x15D54, 0x157D0 },
    // game 0.2.0 (staging 2026-12-09, Steam build 27267753): mapped from 6567 with port_tools (fnpair/offpair, chk_6567.py)
    { "48a77946f76f", 32450048,
      0xC3AB30, { 0xEADB99, 0xEAFE60 },
      0x32B690,
      0x869D49, 0x851D80, 0x86A8D6, 0xC470E0, "4889fa4c89f1", 1,
      0x866650, "3a9c2470020000", 7,
      0x84683A, 0x118B270, 0x869676, 0x8517E0, 0x118B0CB, 0x118B15D,
      0x11E5A62, 0x11E598F, 0x178A870,
      { 0x20E27C8, 0x1B7B4F8, 0x1B7B4F0, 0x20E2840, 0x1715B50, 0x1767D8E },
      0x15750, 0x15B3C, 0x15BF4, 0x15680 },
    // game 0.2.0 (staging 2026-12-10, Steam build 27290801, wheels + articulation): mapped from 48a7 with port_tools
    // (fnpair/offpair, port_5c25.py, chk_6567.py); site fields +0x20
    { "5c25db8fe242", 32745472,
      0xC74CF0, { 0xEE85D9, 0xEEA8A0 },
      0x35B6D0,
      0x8A2D11, 0x88AEC0, 0x8A2D56, 0xC812A0, "4c89e24c89f1", 2,
      0x89F800, "3a9c2490020000", 7,
      0x87F81A, 0x11C7530, 0x8A2628, 0x88A920, 0x11C738B, 0x11C741D,
      0x1225BB1, 0x1225ADE, 0x17C9DF0,
      { 0x21297A8, 0x1BBB4F8, 0x1BBB4F0, 0x2129820, 0x17550D0, 0x17A730E },
      0x15770, 0x15B5C, 0x15C14, 0x156A0 },
};
static const LightBuild* g_light = nullptr;

extern "C" uint64_t g_kitLightSprings;
extern "C" void KitHudThunkR15();
extern "C" void KitHudLateThunkR15();
extern "C" void KitHudThunkRdi();
extern "C" void KitHudLateThunkRdi();
extern "C" void KitHudThunkR12();
extern "C" void KitHudLateThunkR12();
extern "C" void KitMouseThunkBl();
extern "C" void KitLightSprings();
extern "C" void KitLightTick(uintptr_t site) { ml::Tick(site); }

static bool PatchLight(const LightBuild& L) {
    g_ib = (uint8_t*)GetModuleHandleW(nullptr);
    uint8_t* stubs = nullptr;                             // 14-byte jumps to this DLL, within 2 GB of the game's code
    for (uintptr_t a = ((uintptr_t)g_ib + 0x4000000) & ~(uintptr_t)0xFFFF; a < (uintptr_t)g_ib + 0x60000000; a += 0x10000)
        if ((stubs = (uint8_t*)VirtualAlloc((void*)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) break;
    if (!stubs || !Near(stubs, g_ib) || !Near(stubs + 0x1000, g_ib + 0x1000)) { Log("kit: no memory near the game: no events"); return false; }
    memset(stubs, 0xCC, 0x1000);
    auto absJmp = [](uint8_t* at, const void* to) { at[0] = 0xFF; at[1] = 0x25; memset(at + 2, 0, 4); uint64_t a = (uint64_t)to; memcpy(at + 6, &a, 8); };
    Writer w;
    std::string got;
    // tick
    if (Call5Is(L.springCalls[0], L.springs) && Call5Is(L.springCalls[1], L.springs)) {
        g_kitLightSprings = (uint64_t)(g_ib + L.springs);
        absJmp(stubs + 0x20, (void*)&KitLightSprings);
        for (auto at : L.springCalls) w.Call(at, stubs + 0x20);
        ml::SetAvailable(ML_TICK, true);
        got += " tick";
    } else Log("kit: the game's springs are not what was expected: no tick");
    // draw_item: the routine's entry goes by KitItemSpyThunk, its body runs from the stub page
    if (ml::Wants(ML_DRAW_ITEM)) {
        if (BytesAre(L.drawItem, "4183f801744a4183f802741cc7828000000000000000c5f857c0c5fa118284000000c3") && BytesAre(L.drawItem + 0x70, "c3")) {
            memcpy(stubs + 0x320, g_ib + L.drawItem, 0x71);
            g_kitItemOrig = (uint64_t)(stubs + 0x320);
            absJmp(stubs + 0x300, (void*)&KitItemSpyThunk);
            w.Jmp(L.drawItem, stubs + 0x300, 0);
            ml::SetAvailable(ML_DRAW_ITEM, true);
            got += " draw_item";
        } else Log("kit: the draw-item routine is not what was expected: no draw_item");
    }
    // frame: the HUD call (debug overlay on) and the call after it (always); the mouse for code mods' windows
    bool imgui = kit::spawner::InitLight(g_ib, L.imgui, Log);
    // the spawner (F10): bring to me, at the station, send back, remove, another one; the game's own catalog and order
    if (imgui) kit::spawner::LightSheet(kit::bring::InitLight(g_ib, L.id, Log));
    if (kit::spawner::LightSheetOn()) kit::excavator::Init(g_ib,L.id,Log);
    if (imgui && Call5Is(L.hudSite, L.hudFn) && Call5Is(L.lateSite, L.lateFn) && BytesAre(L.lateSite - 6, L.lateBefore) &&
        BytesAre(L.mouseSite, L.mouseBytes)) {
        g_kitHudNext = (uint64_t)(g_ib + L.hudFn);
        absJmp(stubs + 0x40, L.siteReg == 2 ? (void*)&KitHudThunkR12 : L.siteReg == 1 ? (void*)&KitHudThunkRdi : (void*)&KitHudThunkR15);
        w.Call(L.hudSite, stubs + 0x40);
        g_kitLateNext = (uint64_t)(g_ib + L.lateFn);
        absJmp(stubs + 0x60, L.siteReg == 2 ? (void*)&KitHudLateThunkR12 : L.siteReg == 1 ? (void*)&KitHudLateThunkRdi : (void*)&KitHudLateThunkR15);
        w.Call(L.lateSite, stubs + 0x60);
        // the mouse: the replaced compare runs again on the stub page, then back
        uint8_t* back = stubs + 0x80;
        memcpy(back, g_ib + L.mouseSite, L.mouseLen);
        absJmp(back + L.mouseLen, g_ib + L.mouseSite + L.mouseLen);
        g_kitMouseNext = (uint64_t)back;
        absJmp(stubs + 0xA0, (void*)&KitMouseThunkBl);
        w.Jmp(L.mouseSite, stubs + 0xA0, L.mouseLen - 5);
        ml::SetAvailable(ML_FRAME, true);
        got += " frame";
        if (kit::spawner::LightSheetOn()) got += " spawner";
        if (ml::Wants(ML_CAB_SCREEN) || ml::Wants(ML_CAMERA)) {
            if (Call5Is(L.cabCall, L.cabDraw) && Call5Is(L.camCall, L.camFn) && BytesAre(L.cabChk1, "48894310") && BytesAre(L.cabChk2, "48894308")) {
                kit::models::SetCab(g_ib + L.cabDraw, g_ib + L.camFn);
                absJmp(stubs + 0xC0, (void*)&KitCabScreenCall);
                absJmp(stubs + 0xE0, (void*)&KitCabCamCall);
                w.Call(L.cabCall, stubs + 0xC0);
                w.Call(L.camCall, stubs + 0xE0);
                ml::SetAvailable(ML_CAB_SCREEN, true);
                ml::SetAvailable(ML_CAMERA, true);
                got += " cab_screen camera";
            } else Log("kit: the game's cab screen code is not what was expected: no cab_screen / camera events");
        }
        if (Call5Is(L.footCall, L.addText) && BytesAre(L.footLea, "488d0d")) {
            kit::notice::SetBuild(L.imgui.gimgui, L.addText);
            if (kit::notice::Init(g_ib, Log)) {
                absJmp(stubs + 0x100, (void*)&KitFooterText);
                w.Call(L.footCall, stubs + 0x100);
            }
        } else Log("kit: the main menu's foot line is not what was expected: the loader shows no line or slip there");
    } else Log("kit: the game's HUD calls are not what was expected: no frame (code mods' windows, the loader's slips)");
    Log("kit: game %s has its own mods: light hooks in (%s), %d code changes; machines come from the game's mods folder",
        L.id, got.empty() ? "none" : got.c_str() + 1, w.n);
    return true;
}

bool LightBuildRunning() { return g_light != nullptr; }

void PatchGame(LogFn log) {
    Log = log;
    // also with no kit mod: the spawner (kit_spawner.cpp) lists the game's own machines
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::error_code ec;
    uint64_t size = fs::file_size(exe, ec);
    const std::string& id = mods::GameId();
    for (auto& L : kLight)
        if (size == L.size && id == L.id) {
            g_light = &L;
            ml::SetSite(true, L.siteMachines, L.siteSeat, L.sitePlayer, L.siteWalkers);
            if (PatchLight(L)) ml::EngineOn();
            return;
        }
    if (size != kit2::kExeSize || (!id.empty() && id != kKitGame)) {
        Log("kit: this dirttown.exe (%s, %llu bytes) is not the build the loader's engine changes are for (%s, %u bytes):"
            " mod files and site edits are in, machine variants, catalog entries and events are not",
            id.empty() ? "build id not found" : id.c_str(), (unsigned long long)size, kKitGame, kit2::kExeSize);
        BranchNotice(size);
        ml::SetSite(false, 0, 0, 0, 0);                   // no figures for this build: Controlled / PlayerPos answer 0
        return;
    }
    PatchImage((uint8_t*)GetModuleHandleW(nullptr));
    ml::EngineOn();
}

}  // namespace kit

// the name a player sees for a mod machine's site record: "hooklift_d379_2" -> "Long-hood dump truck 2" (the
// catalog's display, the game's number kept), "delivered_" taken off. 0 for anything that is not a mod's catalog
// machine: the asker names it its own way. For code mods (the trainer's labels); the record names stay as they are.
extern "C" int ModLoaderMachineDisplay(const char* record, char* out, unsigned n) {
    if (!record || !out || !n) return 0;
    std::string r = record;
    if (r.rfind("delivered_", 0) == 0) r.erase(0, 10);
    std::string num;
    size_t u = r.find_last_of('_');
    if (u != std::string::npos && u + 1 < r.size() && r.find_first_not_of("0123456789", u + 1) == std::string::npos) {
        num = r.substr(u + 1); r.resize(u);
    }
    for (const auto& e : kit::g_cat)
        if (e.type == "machine" && e.name == r && !e.display.empty()) {
            snprintf(out, n, num.empty() ? "%s" : "%s %s", e.display.c_str(), num.c_str());
            return 1;
        }
    return 0;
}
