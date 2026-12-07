// The HT75 hooklift water tank's water (the kit's HT75 mod, Nexus 65), written for the loader: the mod's own
// water code is part of a newer kit than the one this loader ports, so this is a re-implementation from its
// README. While you drive a hooklift carrying a box whose name holds "ht75":
//   Alt+I  fill on/off   - takes water from wet cells within 2.5 m of the rear outlet whose surface is at most
//                          3 m below it; stops when the tank is full or no water is in reach
//   Alt+O  unload on/off - water out of the rear outlet onto the ground below, where the game makes it flow;
//                          the mesh's stream_<k>_<f> parts show the jet (k = length, f = animation frame)
// A gauge at the top left shows the tank (18 m3). The water in a tank is not saved.
// The same for water tanker trailers (catalog water_tank = true: mods/heavy_haul's tanker, trailers tanker / tanker_N): Alt+I / Alt+O while
// you drive the tractor it is hitched to (trailer +0xDA8 = the towing machine); 34 m3, three jets from the rear
// spray bar (nozzles y 0.72, z -1.95) (parts stream_<k>_<f> of tanker.mesh), water spread across 2.25 m behind it. Trailer (vtable 0x1D46DD0):
// axes float4 x3 at +0x10E0, position double4 at +0x1120.
//
// Game build 0.1.0 6681a977bee2 (staging). S = the session; the site's ground (S + 0x3850) holds the water:
//   cell size f32 S+0x38FC (0.25 m); W, H, blocks per row i32 S+0x38EC/0x38B0/0x38B4; origin cell S+0x390C/0x38D0;
//   cell = (floor(z/cs) - z0) * W + floor(x/cs) - x0; block = (lz>>5) * bpr + (lx>>5)
//   depth (m) per cell: vector<float> S+0x39F0, overridden by pending edits, unordered_map<u32, float> S+0x3A08
//   (buckets), S+0x3A10 (bucket count), S+0x3A20 (count); ground top: 0x73AB70(ground, cell) -> record, top =
//   sum of the floats at +0, +0x10, +0x14, +0x18, +0x1C. SetWaterDepth 0x753190(ground, cell, depth) - what the
//   game's springs (0xC98630) use, keeping the double at S+0x1D150 (the water ledger) in step.
//   Guest (multiplayer client) byte S+0x15A8A; per-block network lock [*(S+0x15B68) + block*64 + 0x2C].
// Machines: vector<Machine*> S+0x14EE0, driven machine number S+0x152EC, Machine+0x08 name (std::string).
// Hooklift (vtable 0x1D47720): the box it carries at +0xF80. Tipper-class box (vtable 0x1D474E0): axes x, y, z
// as float4 at +0x1200/+0x1210/+0x1220, position double4 at +0x1240. Its draw (0x202BF0) passes every part's
// draw item through 0x2AF920(box, item, 2) at 0x202EEC: item +0x48 = y of the part's position (double),
// +0x7A = the mesh's draw record (u16); model *(box+0x588): parts (0x50 bytes, name first) at +0/+8, draw
// records (0x2C bytes, part index first) at +0x18/+0x20.
#include "kit_water.h"
#include "ml_api.h"
#include "kit_stable.h"
#include "kit_spawner.h"
#include "mod_config.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {
using std::uintptr_t;
uint8_t* g_ib = nullptr;
bool g_on = false;

// the game's routines
using SpringsFn = void (*)(uintptr_t s);
using CellFn = const float* (*)(uintptr_t ground, uint32_t cell);
using SetDepthFn = void (*)(uintptr_t ground, uint32_t cell, float depth);
using DrawItemFn = uint64_t (*)(uintptr_t box, uint8_t* item, uint64_t mode, uint64_t r9);
using SetPosFn = void (*)(const float* pos, int cond, const float* pivot);
using BeginFn = bool (*)(const char* name, bool* open, int flags);
using EndFn = void (*)();
using TextCFn = void (*)(const float* rgba, const char* fmt, ...);
SpringsFn Springs; CellFn CellAt; SetDepthFn SetDepth; DrawItemFn DrawItem;
SetPosFn SetPos; BeginFn Begin; EndFn End; TextCFn TextC;

constexpr uint32_t RVA_SPRINGS = 0xCB6370, RVA_CELL = 0x750230, RVA_SETDEPTH = 0x768950, RVA_DRAWITEM = 0x2BB3C0;
constexpr uint32_t RVA_SETPOS = 0x17DC790, RVA_BEGIN = 0x1803750, RVA_END = 0x1810070, RVA_TEXTC = 0x186BD10;
constexpr uint32_t VT_HOOKLIFT = 0x1D802C0, VT_TIPPER = 0x1D80080, VT_TRAILER = 0x1D7F970;
constexpr float REACH = 2.5f, BELOW = 3.0f;          // the fill reaches water this far from the outlet, this far below

struct GStr { const char* p; uint64_t n; };
// a tank: the HT75 box on a hooklift, or the tanker trailer. Its outlet and the jets' ends in its own axes.
struct Kind {
    const char* title; float cap, fill, pour; uint32_t axes, pos;   // m3, m3/s; offsets of the axes and position
    float outY, outZ;                                               // where the fill reaches from
    float jetY0, jetDY, jetZ0, jetDZ;                               // jet k ends at (0, jetY0 - jetDY k, jetZ0 - jetDZ k)
    int spreadX, spreadZ;                                           // cells either side of the landing spot
};
const Kind HT75 = { "HT75 water", 18.0f, 0.6f, 0.6f, 0x1240, 0x1280, 0.35f, -2.6f, -0.13f, 0.245f, -3.2f, 0.08f, 2, 2 };
const Kind TANKER = { "Water tanker", 34.0f, 1.0f, 0.8f, 0x1120, 0x1160, 0.72f, -1.95f, 0.63f, 0.25f, -2.35f, 0.06f, 4, 1 };
struct Tank { float vol = 0; bool fill = false, pour = false; int jet = 0; };

SRWLOCK g_lock = SRWLOCK_INIT;
std::map<std::string, Tank> g_tanks;                    // by box name ("ht75box_1234")
std::map<uintptr_t, std::vector<int8_t>> g_streams;     // model -> per draw record: k*3+f of a stream part, or -1
// what the gauge shows (written by the tick, read by the HUD; both on the main thread)
struct Gauge { ULONGLONG seen = 0; float vol = 0; bool fill = false, pour = false; char note[96] = ""; ULONGLONG noteUntil = 0; unsigned noteId = 0; const Kind* kind = &HT75; } g_gauge;
uint32_t g_tick = 0;

template <class T> T At(uintptr_t a) { return *(const T*)a; }

bool HasHt75(uintptr_t machine) {
    GStr n = At<GStr>(machine + 8);
    if (!n.p || n.n < 4 || n.n > 256) return false;
    for (uint64_t i = 0; i + 4 <= n.n; i++) if (!memcmp(n.p + i, "ht75", 4)) return true;
    return false;
}
std::string Name(uintptr_t machine) { GStr n = At<GStr>(machine + 8); return std::string(n.p, (size_t)n.n); }
std::vector<std::string> g_tankRows;                    // catalog rows with water_tank = true (machines <row>, <row>_N)
bool IsTanker(uintptr_t m) {
    if (!m || At<uintptr_t>(m) != (uintptr_t)(g_ib + VT_TRAILER)) return false;
    GStr n = At<GStr>(m + 8);
    if (!n.p || n.n >= 64) return false;
    for (auto& r : g_tankRows)
        if (n.n >= r.size() && !memcmp(n.p, r.data(), r.size()) && (n.n == r.size() || n.p[r.size()] == '_')) return true;
    return false;
}

// the tank of what you drive: the HT75 box a hooklift carries, or the tanker a tractor tows (0 otherwise)
uintptr_t DrivenTank(uintptr_t s, const Kind*& kind) {
    int seat = At<int>(s + 0x152EC);
    uintptr_t b = At<uintptr_t>(s + 0x14EE0), e = At<uintptr_t>(s + 0x14EE8);
    if (seat < 0 || !b || (uint64_t)seat >= (e - b) / 8) return 0;
    uintptr_t hl = At<uintptr_t>(b + (uint64_t)seat * 8);
    if (!hl) return 0;
    if (At<uintptr_t>(hl) == (uintptr_t)(g_ib + VT_HOOKLIFT)) {
        uintptr_t box = At<uintptr_t>(hl + 0xF80);
        if (!box || At<uintptr_t>(box) != (uintptr_t)(g_ib + VT_TIPPER) || !HasHt75(box)) return 0;
        kind = &HT75;
        return box;
    }
    for (uintptr_t q = b; q < e && (e - b) / 8 < 4096; q += 8) {
        uintptr_t m = At<uintptr_t>(q);
        if (IsTanker(m) && At<uintptr_t>(m + 0xDA8) == hl) { kind = &TANKER; return m; }
    }
    return 0;
}

struct V3 { double x, y, z; };
V3 World(uintptr_t box, const Kind* k, float lx, float ly, float lz) {      // a point in the tank's own axes, in the world
    const float* c0 = (const float*)(box + k->axes); const float* c1 = c0 + 4; const float* c2 = c0 + 8;
    const double* p = (const double*)(box + k->pos);
    return { p[0] + c0[0] * lx + c1[0] * ly + c2[0] * lz, p[1] + c0[1] * lx + c1[1] * ly + c2[1] * lz, p[2] + c0[2] * lx + c1[2] * ly + c2[2] * lz };
}

struct Grid {
    uintptr_t s, ground; float cs; int w, h, bpr, x0, z0;
    explicit Grid(uintptr_t s_) : s(s_), ground(s_ + 0x3850), cs(At<float>(s_ + 0x38FC)), w(At<int>(s_ + 0x38EC)), h(At<int>(s_ + 0x38F0)),
                                  bpr(At<int>(s_ + 0x38F4)), x0(At<int>(s_ + 0x390C)), z0(At<int>(s_ + 0x3910)) {}
    bool Ok() const { return cs > 0.01f && cs < 10 && w > 0 && h > 0 && bpr > 0; }
    bool Cell(double x, double z, int& lx, int& lz) const {
        lx = (int)std::floor((float)x / cs) - x0; lz = (int)std::floor((float)z / cs) - z0;
        return lx >= 0 && lz >= 0 && lx < w && lz < h;
    }
    bool Locked(int lx, int lz) const {                  // another player's machine owns this block (network)
        uintptr_t t = At<uintptr_t>(s + 0x15B68);
        return t && At<uint8_t>(t + (uint64_t)((lz >> 5) * bpr + (lx >> 5)) * 64 + 0x2C);
    }
    float Depth(uint32_t cell) const {                   // as the springs read it: a pending edit, or the array
        if (At<uint64_t>(s + 0x3A20)) {
            uint64_t nb = At<uint64_t>(s + 0x3A10);
            uintptr_t buckets = At<uintptr_t>(s + 0x3A08);
            if (nb && buckets) {
                uintptr_t prev = At<uintptr_t>(buckets + (cell % nb) * 8);
                if (prev) for (uintptr_t n = At<uintptr_t>(prev); n; n = At<uintptr_t>(n)) {
                    uint32_t k = At<uint32_t>(n + 8);
                    if (k == cell) return At<float>(n + 0xC);
                    if (k % nb != cell % nb) break;
                }
            }
        }
        uintptr_t a = At<uintptr_t>(s + 0x39F0), e = At<uintptr_t>(s + 0x39F8);
        return a && (uint64_t)cell < (e - a) / 4 ? At<float>(a + (uint64_t)cell * 4) : 0.f;
    }
    float Top(uint32_t cell) const { const float* r = CellAt(ground, cell); return r[0] + r[4] + r[5] + r[6] + r[7]; }
    bool Room() const { return At<uint64_t>(s + 0x3A20) < 0x1F000; }   // the game drops edits past 0x1FFFF
    void Set(uint32_t cell, float old, float now) {
        *(double*)(s + 0x1D150) += ((double)now - old) * cs * cs;
        SetDepth(ground, cell, now);
    }
};

void Note(const char* t) { snprintf(g_gauge.note, sizeof g_gauge.note, "%s", t); g_gauge.noteUntil = GetTickCount64() + 3000; g_gauge.noteId++; }

bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool OurWindow() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }

// once per simulation tick (60 Hz), on the game's main thread, right after the game's springs
void Tick(uintptr_t s) {
    g_tick++;
    static bool lastI = false, lastO = false;
    if (At<uint8_t>(s + 0x15A8A) || At<uint8_t>(s + 0x7770)) return;   // a guest's water is the host's; no water on this site
    const Kind* kind = &HT75;
    uintptr_t box = DrivenTank(s, kind);
    // the keys: mod_configs\water_tanks.ini (Alt+I / Alt+O unless changed there)
    bool fg = OurWindow();
    bool i = fg && cfg::Held(cfg::Key("water_tanks", "fill from water")), o = fg && cfg::Held(cfg::Key("water_tanks", "spray it out"));
    bool pressI = i && !lastI, pressO = o && !lastO;
    lastI = i; lastO = o;
    if (!box) return;
    Grid g(s);
    if (!g.Ok()) return;

    std::string name = Name(box);
    AcquireSRWLockExclusive(&g_lock);
    Tank t = g_tanks[name];
    ReleaseSRWLockExclusive(&g_lock);
    if (pressI) { t.fill = !t.fill; if (t.fill) t.pour = false; }
    if (pressO) { t.pour = !t.pour; if (t.pour) t.fill = false; }
    const float CAPACITY = kind->cap, FILL_RATE = kind->fill, POUR_RATE = kind->pour;
    if (t.fill && t.vol >= CAPACITY - 1e-3f) { t.fill = false; Note("The tank is full"); }
    if (t.pour && t.vol <= 1e-4f) { t.pour = false; t.vol = 0; Note("The tank is empty"); }

    if (t.fill) {
        V3 out = World(box, kind, 0, kind->outY, kind->outZ);
        int r = (int)std::ceil(REACH / g.cs), cx, cz;
        struct C { uint32_t cell; float d; };
        std::vector<C> wet;
        double avail = 0;
        if (g.Cell(out.x, out.z, cx, cz))
            for (int dz = -r; dz <= r; dz++)
                for (int dx = -r; dx <= r; dx++) {
                    int lx = cx + dx, lz = cz + dz;
                    if (lx < 0 || lz < 0 || lx >= g.w || lz >= g.h || (dx * dx + dz * dz) * g.cs * g.cs > REACH * REACH) continue;
                    uint32_t cell = (uint32_t)(lz * g.w + lx);
                    float d = g.Depth(cell);
                    if (d < 0.005f || g.Top(cell) + d < out.y - BELOW || g.Locked(lx, lz)) continue;
                    wet.push_back({ cell, d }); avail += d;
                }
        avail *= g.cs * g.cs;
        if (avail < 0.01) { t.fill = false; Note("No water in reach of the outlet"); }
        else if (g.Room()) {
            double take = std::min<double>({ FILL_RATE / 60.0, CAPACITY - t.vol, avail * 0.5 });
            double keep = 1.0 - take / avail;                // every wet cell gives the same share of its water
            for (auto& c : wet) g.Set(c.cell, c.d, (float)(c.d * keep));
            t.vol += (float)take;
        }
    }
    if (t.pour) {
        // the jet that reaches the ground: stream_k reaches 0.13 + 0.245 k m below the outlet's base, landing
        // about 3.2 + 0.08 k m behind the box's origin
        int k = 11;
        for (int j = 0; j < 12; j++) {
            V3 end = World(box, kind, 0, kind->jetY0 - kind->jetDY * j, kind->jetZ0 - kind->jetDZ * j);
            int lx, lz;
            if (!g.Cell(end.x, end.z, lx, lz)) continue;
            uint32_t cell = (uint32_t)(lz * g.w + lx);
            if (end.y <= g.Top(cell) + g.Depth(cell) + 0.05) { k = j; break; }
        }
        t.jet = k;
        V3 land = World(box, kind, 0, 0, kind->jetZ0 - kind->jetDZ * k);
        int cx, cz;
        if (g.Cell(land.x, land.z, cx, cz) && g.Room()) {
            double give = std::min<double>(POUR_RATE / 60.0, t.vol);
            std::vector<uint32_t> cells;
            // cells across the tank (its x axis) and along it, around the landing spot
            const float* ax = (const float*)(box + kind->axes); const float* az = ax + 8;
            float hx = ax[0], hz = ax[2], fx = az[0], fz = az[2];
            for (int dz = -kind->spreadZ; dz <= kind->spreadZ; dz++)
                for (int dx = -kind->spreadX; dx <= kind->spreadX; dx++) {
                    int lx = cx + (int)std::lround(dx * hx + dz * fx), lz = cz + (int)std::lround(dx * hz + dz * fz);
                    if (lx >= 0 && lz >= 0 && lx < g.w && lz < g.h && !g.Locked(lx, lz)) cells.push_back((uint32_t)(lz * g.w + lx));
                }
            if (!cells.empty()) {
                float add = (float)(give / (cells.size() * g.cs * g.cs));
                for (auto c : cells) { float d = g.Depth(c); g.Set(c, d, d + add); }
                t.vol -= (float)give;
                if (t.vol < 0) t.vol = 0;
            }
        }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_tanks[name] = t;
    ReleaseSRWLockExclusive(&g_lock);
    g_gauge.seen = GetTickCount64(); g_gauge.vol = t.vol; g_gauge.fill = t.fill; g_gauge.pour = t.pour; g_gauge.kind = kind;
}

void TickGuarded(uintptr_t s) {
    __try { Tick(s); } __except (EXCEPTION_EXECUTE_HANDLER) {
        static bool said; if (!said) { said = true; OutputDebugStringA("kit water: a read failed; water off for this tick\n"); }
    }
}

// the stream parts of a model, by draw record (read from the game: no lock held)
std::vector<int8_t> ReadStreams(uintptr_t model) {
    std::vector<int8_t> v;
    uintptr_t pb = At<uintptr_t>(model), pe = At<uintptr_t>(model + 8), rb = At<uintptr_t>(model + 0x18), re = At<uintptr_t>(model + 0x20);
    uint64_t np = (pe - pb) / 0x50, nr = (re - rb) / 0x2C;
    for (uint64_t r = 0; r < nr && r < 4096; r++) {
        uint32_t part = At<uint32_t>(rb + r * 0x2C);
        int8_t code = -1;
        if (part < np) {
            GStr n = At<GStr>(pb + part * 0x50);
            int k, f; char tail;
            std::string s(n.p, (size_t)std::min<uint64_t>(n.n, 64));
            if (sscanf(s.c_str(), "stream_%d_%d%c", &k, &f, &tail) == 2 && k >= 0 && k < 12 && f >= 0 && f < 3) code = (int8_t)(k * 3 + f);
        }
        v.push_back(code);
    }
    return v;
}

void HideStreams(uintptr_t box, uint8_t* item) {
    if (!(At<uintptr_t>(box) == (uintptr_t)(g_ib + VT_TIPPER) && HasHt75(box)) && !IsTanker(box)) return;
    uintptr_t model = At<uintptr_t>(box + 0x588);
    if (!model) return;
    uint16_t rec = *(const uint16_t*)(item + 0x7A);
    std::string name = Name(box);
    int code = -2;
    bool pour = false; int jet = 0;
    AcquireSRWLockShared(&g_lock);
    auto it = g_streams.find(model);
    if (it != g_streams.end()) code = rec < it->second.size() ? it->second[rec] : -1;
    auto t = g_tanks.find(name);
    if (t != g_tanks.end()) { pour = t->second.pour; jet = t->second.jet; }
    ReleaseSRWLockShared(&g_lock);
    if (code == -2) {                                    // first sight of this model
        auto v = ReadStreams(model);
        code = rec < v.size() ? v[rec] : -1;
        AcquireSRWLockExclusive(&g_lock);
        g_streams[model] = std::move(v);
        ReleaseSRWLockExclusive(&g_lock);
    }
    if (code >= 0 && !(pour && code == jet * 3 + (int)((g_tick / 6) % 3)))
        *(double*)(item + 0x48) -= 10000.0;              // out of sight below the ground
}
void HideStreamsGuarded(uintptr_t box, uint8_t* item) { __try { HideStreams(box, item); } __except (EXCEPTION_EXECUTE_HANDLER) {} }

void DrawGauge() {
    if (kit::spawner::On()) return;                       // the paper HUD draws all of this (kit_spawner.cpp)
    if (!g_gauge.seen || GetTickCount64() - g_gauge.seen > 500) return;
    static const float pos[2] = { 40.f, 60.f }, pivot[2] = { 0.f, 0.f };
    static const float white[4] = { 1, 1, 1, 1 }, blue[4] = { 0.45f, 0.75f, 1, 1 }, grey[4] = { 0.7f, 0.7f, 0.7f, 1 }, amber[4] = { 1, 0.8f, 0.3f, 1 };
    SetPos(pos, 1, pivot);                                // ImGuiCond_Always
    // NoTitleBar | NoResize | NoMove | AlwaysAutoResize | NoSavedSettings | NoMouseInputs
    if (Begin("Water tank##kitwater", nullptr, 0x1 | 0x2 | 0x4 | 0x40 | 0x100 | 0x200)) {
        char line[128], bar[24];
        const float CAPACITY = g_gauge.kind->cap;
        int n = (int)std::lround(g_gauge.vol / CAPACITY * 20);
        for (int i = 0; i < 20; i++) bar[i] = i < n ? '#' : '.';
        bar[20] = 0;
        snprintf(line, sizeof line, "%s  %4.1f / %.0f m3", g_gauge.kind->title, g_gauge.vol, CAPACITY); TextC(white, "%s", line);
        snprintf(line, sizeof line, "[%s]", bar); TextC(blue, "%s", line);
        std::string kf = cfg::Name(cfg::Key("water_tanks", "fill from water")), kp = cfg::Name(cfg::Key("water_tanks", "spray it out"));
        TextC(g_gauge.fill ? blue : grey, "%s  fill: %s", kf.c_str(), g_gauge.fill ? "ON" : "off");
        TextC(g_gauge.pour ? blue : grey, "%s  unload: %s", kp.c_str(), g_gauge.pour ? "ON" : "off");
        if (GetTickCount64() < g_gauge.noteUntil) TextC(amber, "%s", g_gauge.note);
    }
    End();
}
}  // namespace

// called through the jumps PatchImage puts at the game's two calls of its springs, and at the box's part draw
extern "C" void KitSprings(uintptr_t s) {
    Springs(s);
    if (g_on) TickGuarded(s);
    kit::stable::Tick(s);                                 // roll help (kit_stable.cpp)
    ml::Tick(s);                                          // code mods' tick (mod.toml events = ["tick"])
}
// the trailer draw's items (kit_models.cpp): the tanker's jets
void kit::water::TrailerItem(uintptr_t m, uint8_t* item) { if (g_on) HideStreamsGuarded(m, item); }
extern "C" uint64_t KitDrawItem(uintptr_t box, uint8_t* item, uint64_t mode, uint64_t r9) {
    if (g_on) HideStreamsGuarded(box, item);
    return DrawItem(box, item, mode, r9);
}
extern "C" void KitGauge() {
    if (!g_on) return;
    __try { DrawGauge(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

namespace kit::water {
void AddTank(const std::string& row) { g_tankRows.push_back(row); }
int Tanks() { return (int)g_tankRows.size(); }
bool GaugeNow(GaugeInfo& g) {
    if (!g_on || !g_gauge.seen || GetTickCount64() - g_gauge.seen > 500) return false;
    g.title = g_gauge.kind->title; g.vol = g_gauge.vol; g.cap = g_gauge.kind->cap; g.fill = g_gauge.fill; g.pour = g_gauge.pour;
    return true;
}
const char* NoteText(unsigned* id) { if (id) *id = g_gauge.noteId; return GetTickCount64() < g_gauge.noteUntil ? g_gauge.note : nullptr; }
bool Init(uint8_t* ib, bool gauge) {
    ::g_ib = ib;                                         // this file's (kit.cpp has its own)
    Springs = (SpringsFn)(ib + RVA_SPRINGS); CellAt = (CellFn)(ib + RVA_CELL); SetDepth = (SetDepthFn)(ib + RVA_SETDEPTH);
    DrawItem = (DrawItemFn)(ib + RVA_DRAWITEM);
    SetPos = (SetPosFn)(ib + RVA_SETPOS); Begin = (BeginFn)(ib + RVA_BEGIN); End = (EndFn)(ib + RVA_END); TextC = (TextCFn)(ib + RVA_TEXTC);
    // the routines must be what this was written against
    static const uint8_t setDepth[] = { 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x49, 0x89, 0xCA };
    static const uint8_t cell[] = { 0x57, 0x56, 0x53, 0x4C, 0x8B, 0x89, 0x18, 0x08, 0x00, 0x00, 0x89, 0xD0, 0x41, 0x89, 0xD0, 0x31 };
    static const uint8_t springs[] = { 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xC4, 0x80 };
    static const uint8_t drawItem[] = { 0x41, 0x83, 0xF8, 0x01, 0x74, 0x4A, 0x41, 0x83, 0xF8, 0x02 };
    bool ok = !memcmp(ib + RVA_SETDEPTH, setDepth, sizeof setDepth) && !memcmp(ib + RVA_CELL, cell, sizeof cell) &&
              !memcmp(ib + RVA_SPRINGS, springs, sizeof springs) && !memcmp(ib + RVA_DRAWITEM, drawItem, sizeof drawItem) &&
              *(const uintptr_t*)(ib + VT_TIPPER + 49 * 8) == (uintptr_t)(ib + 0x211940);
    (void)gauge;
    g_on = ok;
    return ok;
}
}  // namespace kit::water
