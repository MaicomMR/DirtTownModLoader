// Where the F6 menu puts things: "Bring to me" machines and loose boxes go to the nearest free, flat, dry spot
// around you, on foot or sitting in a machine.
//
// The game's own bring (an order with deliver = 1 and to-station = 0, game build 0.1.0 6681a977bee2, staging):
// the put-down 0xCBBEC0 asks 0xCB98E0 for a place, which is
//   - beside a forward station when you are near one (0xCA9AA0 finds it, 0xCA9FC0 places), else
//   - in the site's delivery area when it has one (S+0x5C60), else
//   - the nearest free spot around you: 0xCA9830 tries rings from the machine's size + 1.5 m out to
//     seat.deliver_reach (40 m, float S+0x133BC), 1.5 m apart, ahead of you first, each spot checked flat
//     (seat.deliver_slope_deg), dry and clear by 0xCA8FC0.
// So near the station a "Bring to me" lands beside the station, which can be 40 m away. And while you sit in a
// machine there is no figure on foot (the avatar deque *(S+0x12010) is empty) and the game refuses the bring
// ("step out of the seat first").
//
// For orders from the F6 menu only:
//   - on foot: a byte (stubs page +0x111) makes 0xCB98E0 skip the station and the delivery area (two small stubs,
//     kit.cpp), so the game's own ring search puts the machine next to you. It stays set until the order is over.
//   - seated: the order goes to the station instead (that needs nobody on foot) and, when the machine is there,
//     it is put down at the nearest free spot around the machine you sit in, its right side first, facing your
//     way (0xCBBEC0 with a place, the game's own put-down: ground height, attachments follow).
//   - loose boxes: spawned like the kit's spawnbox does (0x100A890) and put down the same way, around you or
//     your machine. The kit's spawnbox put them 4 m east of the figure on foot, on whatever was there, and
//     did nothing while you were seated.
//
// Game data used: machines vector<Machine*> S+0x14EE0; driven machine number i32 S+0x152EC; local player
// i32 S+0x153B4, first player machine number i64 S+0x14E10; tick u32 S+0x16A58; order under way byte S+0x11330.
// Machine: +0x08 name (std::string), +0xED0 heading of a figure on foot (radians; the game's bring uses it),
// 0x19C9B60(out double4, m) centre, 0x19C9C80(out float4, m) rotation (x, y, z, w). Footprint 0xCA7D40(site, n, 0,
// out 0x30 bytes: four extents, then a vector freed with 0x1B0E4E0(p, size)).
#include "kit_bring.h"
#include "kit_models.h"
#include "kit_stable.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" std::uint64_t KitBoxPrefix(const char* row);   // kit.cpp
extern "C" std::uint64_t g_kitLooseFlag;                  // kit_thunks.asm: the byte that lifts the 16-container check

namespace kbr {                     // (named: the offline test builds all the files as one)
using std::uintptr_t;
void NoLog(const char*, ...) {}
kit::bring::LogFn Log = NoLog;
uint8_t* g_flag = nullptr;          // read by the two stubs in 0xCB98E0
bool g_ok = false;

using FootFn = bool (*)(uintptr_t site, uint64_t n, uint64_t zero, void* out);
using RingFn = bool (*)(uintptr_t site, void* foot, float x, float z, float yaw, float off, float r0, float rmax, float* ox, float* oz, int check);
using PutFn = bool (*)(uintptr_t site, uint64_t n, uint64_t player, const float* xzYaw, int record);
using SpawnFn = void* (*)(void* result, uintptr_t site, void* request);
using CentreFn = double* (*)(double* out, uintptr_t m);
using RotFn = float* (*)(float* out, uintptr_t m);
using FreeFn = void (*)(void* p, uint64_t size);
FootFn Foot; RingFn Ring; PutFn Put; SpawnFn Spawn; CentreFn Centre; RotFn Rot; FreeFn Free;

constexpr uint32_t RVA_FOOT = 0xCC5B40, RVA_RING = 0xCC7630, RVA_PUT = 0xCDA8A0, RVA_SPAWN = 0x102DDD0;
constexpr uint32_t RVA_CENTRE = 0x19FEC60, RVA_ROT = 0x19FED80, RVA_FREE = 0x1B43BE0;
// the forward station nearest a place, and a free spot beside it (see RestationBody)
using StationFn = uintptr_t (*)(uintptr_t site, const double* pos, uintptr_t exclude);
using BesideFn = bool (*)(uintptr_t site, uintptr_t station, void* foot, float* x, float* z, float* yaw);
constexpr uint32_t RVA_STATION = 0xCC78A0, RVA_BESIDE = 0xCC7DC0;
StationFn Station = nullptr; BesideFn Beside = nullptr;
constexpr float kPi = 3.14159265f;

template <class T> T At(uintptr_t a) { return *(const T*)a; }
struct GStr { const char* p; uint64_t n; };

uint64_t Count(uintptr_t s) { uintptr_t b = At<uintptr_t>(s + 0x14EE0), e = At<uintptr_t>(s + 0x14EE8); return b && e > b ? (e - b) / 8 : 0; }
uintptr_t Mach(uintptr_t s, uint64_t n) { return n < Count(s) ? At<uintptr_t>(At<uintptr_t>(s + 0x14EE0) + n * 8) : 0; }
std::string Name(uintptr_t m) {
    GStr g = At<GStr>(m + 8);
    return g.p && g.n < 256 ? std::string(g.p, (size_t)g.n) : std::string();
}
uint32_t Tick(uintptr_t s) { return At<uint32_t>(s + 0x16A58); }
// On foot as the game's bring sees it (0xCD1C10 refuses "step out of the seat first" otherwise): a figure in the
// avatar deque, and 0xC94740 (site) -> true, which is control mode +0x152F0 == 2 with the figure the one controlled.
// The figure stays in the deque while you sit in a machine, so the deque alone is not enough.
using FootModeFn = bool (*)(uintptr_t site);
constexpr uint32_t RVA_FOOTMODE = 0xC94740;
FootModeFn FootMode = nullptr;
bool OnFoot(uintptr_t s) {
    uintptr_t d = At<uintptr_t>(s + 0x12010);
    if (!d || At<uintptr_t>(d + 0x10) == At<uintptr_t>(d + 0x30)) return false;
    return FootMode ? FootMode(s) : At<int32_t>(s + 0x152F0) == 2;
}

struct Footprint {                  // what 0xCA7D40 fills in
    float e[4]; uint64_t pad; uint8_t* vb; uint8_t* ve; uint8_t* vc;
    ~Footprint() { if (vb) Free(vb, (uint64_t)(vc - vb)); }
    float Radius() const { return std::sqrt(std::max(e[0] * e[0], e[1] * e[1]) + std::max(e[2] * e[2], e[3] * e[3])); }
};
bool GetFoot(uintptr_t s, uint64_t n, Footprint& f) {
    memset(&f, 0, sizeof f);
    return Mach(s, n) && Foot(s, n, 0, &f);
}

// who things are brought to: the figure on foot, or the machine you sit in
struct Ref { uint64_t n = 0; uintptr_t m = 0; double x = 0, z = 0; float yaw = 0; bool seated = false; };
bool GetRef(uintptr_t s, Ref& r) {
    uint64_t cnt = Count(s);
    if (OnFoot(s)) {
        int64_t n = (int64_t)At<int32_t>(s + 0x153B4) + At<int64_t>(s + 0x14E10);
        uintptr_t m = n >= 0 && (uint64_t)n < cnt ? Mach(s, (uint64_t)n) : 0;
        if (!m) {                                         // the first figure on foot
            uintptr_t first = At<uintptr_t>(At<uintptr_t>(s + 0x12010) + 0x10);
            for (uint64_t i = 0; i < cnt && !m; i++) if (Mach(s, i) == first) { m = first; n = (int64_t)i; }
        }
        if (!m) return false;
        r.n = (uint64_t)n; r.m = m; r.seated = false; r.yaw = At<float>(m + 0xED0);
    } else {
        int32_t seat = At<int32_t>(s + 0x152EC);
        if (seat < 0 || (uint64_t)seat >= cnt || !Mach(s, (uint64_t)seat)) return false;
        r.n = (uint64_t)seat; r.m = Mach(s, r.n); r.seated = true;
        alignas(16) float q[4];
        Rot(q, r.m);                                     // its forward (+z) in the world, as a heading (x = sin, z = cos)
        float fx = 2 * (q[0] * q[2] + q[3] * q[1]), fz = 1 - 2 * (q[0] * q[0] + q[1] * q[1]);
        r.yaw = (fx * fx + fz * fz > 1e-6f) ? std::atan2(fx, fz) : 0.0f;
    }
    alignas(32) double c[4];
    if (r.seated) (*(void* (***)(double*, uintptr_t))r.m)[22](c, r.m);   // a machine's position (vtable slot 22)
    else Centre(c, r.m);                                                     // the figure's centre (0x19C9B60 is the figure's)
    r.x = c[0]; r.z = c[2];
    return std::isfinite(r.x) && std::isfinite(r.z) && std::isfinite(r.yaw);
}

// the nearest free, flat, dry spot around ref for machine n, then the game's put-down there
bool PutNear(uintptr_t s, uint64_t n, const Ref& ref, float& ox, float& oz) {
    Footprint f;
    if (!GetFoot(s, n, f)) return false;
    float r0 = f.Radius() + 1.5f;                          // as the game's own bring
    if (ref.seated) { Footprint v; if (GetFoot(s, ref.n, v)) r0 += v.Radius(); }
    float reach = At<float>(s + 0x133BC);
    if (!(reach >= 5.0f && reach <= 500.0f)) reach = 40.0f;
    float rmax = std::max(reach, r0 + 20.0f);
    float off = ref.seated ? kPi / 2 : 0.0f;               // seated: beside the machine, not in its way
    if (!Ring(s, &f, (float)ref.x, (float)ref.z, ref.yaw, off, r0, rmax, &ox, &oz, 1)) return false;
    float p[3] = { ox, oz, ref.yaw };
    return Put(s, n, 0, p, 1);
}

// a delivery made while seated: the machine comes to the station, then here
SRWLOCK g_lock = SRWLOCK_INIT;
struct Pending { bool on = false; std::string row; uint64_t seat = 0; uint32_t until = 0; std::vector<uintptr_t> before; };
Pending g_pend;
uint32_t g_flagUntil = 0;

bool Known(const std::vector<uintptr_t>& v, uintptr_t m) { return std::find(v.begin(), v.end(), m) != v.end(); }
bool IsRow(const std::string& nm, const std::string& row) {   // row, or row_<number> (a second one of it)
    if (nm.compare(0, row.size(), row) != 0) return false;
    if (nm.size() == row.size()) return true;
    if (nm[row.size()] != '_' || nm.size() == row.size() + 1) return false;
    for (size_t i = row.size() + 1; i < nm.size(); i++) if (nm[i] < '0' || nm[i] > '9') return false;
    return true;
}

void TickBody(uintptr_t s) {
    bool underWay = At<uint8_t>(s + 0x11330) != 0;
    if (*g_flag && (!underWay || (int32_t)(Tick(s) - g_flagUntil) > 0)) *g_flag = 0;
    AcquireSRWLockExclusive(&g_lock);
    Pending p = g_pend;
    ReleaseSRWLockExclusive(&g_lock);
    if (!p.on) return;
    uint64_t found = UINT64_MAX;
    for (uint64_t i = 0, c = Count(s); i < c; i++) {
        uintptr_t m = Mach(s, i);
        if (m && !Known(p.before, m) && IsRow(Name(m), p.row)) { found = i; break; }
    }
    bool done = true;
    if (found != UINT64_MAX) {
        Ref ref; float ox = 0, oz = 0;
        bool ok = GetRef(s, ref) && ref.seated && PutNear(s, found, ref, ox, oz);
        if (ok) Log("kit: %s put down beside %s at (%.1f, %.1f)", Name(Mach(s, found)).c_str(), Name(ref.m).c_str(), ox, oz);
        else Log("kit: %s stays at the station: no free spot beside your machine (or you got out)", Name(Mach(s, found)).c_str());
    } else if (!underWay || (int32_t)(Tick(s) - p.until) > 0) {
        Log("kit: %s did not come (the order was refused or ended); nothing to put beside your machine", p.row.c_str());
    } else done = false;
    if (done) { AcquireSRWLockExclusive(&g_lock); g_pend.on = false; ReleaseSRWLockExclusive(&g_lock); }
}

uint32_t BeforeOrderBody(uintptr_t s, const char* row, uint32_t flags) {
    if ((flags >> 16) & 0xFF) return flags;                // "Spawn at station": the game's way
    if (OnFoot(s)) {                                       // the game's bring, without the station and delivery area
        *g_flag = 1; g_flagUntil = Tick(s) + 60 * 30;
        return flags;
    }
    Ref ref;
    if (!GetRef(s, ref)) return flags;                     // the game says why
    Pending p;
    p.on = true; p.row = row; p.seat = ref.n; p.until = Tick(s) + 60 * 30;
    for (uint64_t i = 0, c = Count(s); i < c; i++) if (uintptr_t m = Mach(s, i)) p.before.push_back(m);
    AcquireSRWLockExclusive(&g_lock); g_pend = std::move(p); ReleaseSRWLockExclusive(&g_lock);
    Log("kit: %s ordered from the seat of %s: it comes to the station, then beside you", row, Name(ref.m).c_str());
    return flags | 0x10000u;                               // to the station
}

void SpawnRaw(void* res, uintptr_t s, void* req) {
    uint8_t* loose = (uint8_t*)g_kitLooseFlag;
    uint8_t was = loose ? *loose : 0;                      // set for good when mod_loader.ini lifts the limit
    if (loose) *loose = 1;                                 // past the game's 16 containers
    __try { Spawn(res, s, req); } __finally { if (loose) *loose = was; }
}

void SpawnBoxBody(uintptr_t s, const char* row) {
    uint64_t pre = KitBoxPrefix(row);
    if (!pre) return;
    Ref ref;
    if (!GetRef(s, ref)) { Log("kit: %s not spawned: nobody on foot and no machine driven", row); return; }
    char name[24];
    memcpy(name, &pre, 8);
    snprintf(name + 8, sizeof name - 8, "%u", Tick(s) % 10000000u);
    size_t len = strlen(name);
    // where it first appears: to your right, clear of the machine you sit in; then put down properly
    float side = 4.0f;
    if (ref.seated) { Footprint v; if (GetFoot(s, ref.n, v)) side += v.Radius(); }
    float rx = std::cos(ref.yaw), rz = -std::sin(ref.yaw);
    alignas(16) uint8_t req[0x100] = {};
    alignas(16) uint8_t res[0x200] = {};
    *(uint8_t**)(req + 0x08) = req + 0x18; *(uint64_t*)(req + 0x10) = 6; memcpy(req + 0x18, "tipper", 7);
    *(float*)(req + 0x28) = (float)ref.x + rx * side;
    *(float*)(req + 0x2C) = (float)ref.z + rz * side;
    *(uint8_t**)(req + 0x38) = req + 0x48; *(uint64_t*)(req + 0x40) = len; memcpy(req + 0x48, name, len + 1);
    req[0x70] = 2;
    SpawnRaw(res, s, req);
    uint64_t n = UINT64_MAX;
    for (uint64_t i = Count(s); i-- > 0;) if (uintptr_t m = Mach(s, i); m && Name(m) == name) { n = i; break; }
    if (n == UINT64_MAX) { Log("kit: %s (%s) not spawned: the game refused it", name, row); return; }
    float ox = 0, oz = 0;
    if (PutNear(s, n, ref, ox, oz)) Log("kit: %s put down %s at (%.1f, %.1f)", name, ref.seated ? "beside your machine" : "next to you", ox, oz);
    else Log("kit: %s stays where it appeared: no free spot near you", name);
}
// a trailer of a mod from the F6 menu: its stock class (cls) named <row>_<tick>, put down next to you or beside
// your machine. The trailer factory hook picks the mod's spec by that name.
void SpawnTrailerBody(uintptr_t s, const char* row, const char* cls) {
    Ref ref;
    if (!GetRef(s, ref)) { Log("kit: %s not spawned: nobody on foot and no machine driven", row); return; }
    char name[16];
    snprintf(name, sizeof name, "%s_%u", row, Tick(s) % 1000000u);
    size_t len = strlen(name), clen = strlen(cls);
    if (len > 15 || clen > 15) return;
    float side = 6.0f;
    if (ref.seated) { Footprint v; if (GetFoot(s, ref.n, v)) side += v.Radius(); }
    float rx = std::cos(ref.yaw), rz = -std::sin(ref.yaw);
    alignas(16) uint8_t req[0x100] = {};
    alignas(16) uint8_t res[0x200] = {};
    *(uint8_t**)(req + 0x08) = req + 0x18; *(uint64_t*)(req + 0x10) = clen; memcpy(req + 0x18, cls, clen + 1);
    *(float*)(req + 0x28) = (float)ref.x + rx * side;
    *(float*)(req + 0x2C) = (float)ref.z + rz * side;
    *(uint8_t**)(req + 0x38) = req + 0x48; *(uint64_t*)(req + 0x40) = len; memcpy(req + 0x48, name, len + 1);
    req[0x70] = 2;
    Spawn(res, s, req);
    uint64_t n = UINT64_MAX;
    for (uint64_t i = Count(s); i-- > 0;) if (uintptr_t m = Mach(s, i); m && Name(m) == name) { n = i; break; }
    if (n == UINT64_MAX) { Log("kit: %s (%s, a %s) not spawned: the game refused it", name, row, cls); return; }
    float ox = 0, oz = 0;
    if (PutNear(s, n, ref, ox, oz)) Log("kit: %s (a %s) put down %s at (%.1f, %.1f)", name, cls, ref.seated ? "beside your machine" : "next to you", ox, oz);
    else Log("kit: %s (a %s) stays where it appeared: no free spot near you", name, cls);
}

// ---- a command file for setting up scenes (tests, screenshots): <game>\mods\kit_cmd.txt, read on the game thread
// about twice a second while in a site, then renamed to kit_cmd.done. One command a line:
//   dump                              every machine: number, name, position
//   put <name> <x> <z> <heading>      the game's put-down (ground height, attachments follow)
//   place <name> <x> <y> <z> <yaw>    the game's PlaceMachineAt 0xEB5C90 (exact height; yaw as that function takes it, deg)
//   spawn <kind> <name> <x> <z>       a machine of a stock kind named <name> (a trailer named lowboy_N gets the mod's spec)
//                                     A mod trailer goes by its stock class: "spawn bale_trailer lowboy_1". A trailer
//                                     row's own name as the kind goes as its stock class too (KitSpawnFix, kit.cpp).
//   ground <x> <z>                    the ground height there
//   peek <name> <hex offset> [n]      n bytes (up to 64) of the machine object, for tests
//   antitip [on|off|log|set db0 db1 kp amax fade0 fade1|loadk <k>|heavyk <k>|kick <name> <rad/s>]   the roll help
//                                     (kit_stable.cpp; loadk: how much the load counts, heavyk: the bed's load mass)
//   antitip fill <name> <material> <m3> [floor top]   the game's bed fill (a trailer's floor and top: its spec's)
//   antitip where <name>              position, lean, pitch and m3 aboard
using PlaceAtFn = void (*)(uintptr_t site, uint64_t n, const double* pos, float yaw, void* opt);
using GroundFn = float (*)(uintptr_t site, float x, float z);
constexpr uint32_t RVA_PLACEAT = 0xED7E50, RVA_GROUND = 0xC97BB0;
PlaceAtFn PlaceAt; GroundFn Ground;
bool g_cmdOk = false;
uint32_t g_cmdNext = 0;
std::string g_cmdPath;

uint64_t ByName(uintptr_t s, const char* nm) {
    for (uint64_t i = 0, c = Count(s); i < c; i++) if (uintptr_t m = Mach(s, i); m && Name(m) == nm) return i;
    return UINT64_MAX;
}
bool SafeName(uintptr_t m, char* out, size_t n) {
    __try { GStr g = At<GStr>(m + 8); if (!g.p || g.n >= n) return false; memcpy(out, g.p, (size_t)g.n); out[g.n] = 0; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// any machine's position: its vtable slot 22 (0xB0), as the trainer reads it (0x19C9B60 is the figure's own centre)
using PosFn = void* (*)(double* out, uintptr_t m);
bool SafeCentre(uintptr_t m, double* c) {
    __try { (*(PosFn**)m)[22](c, m); return std::isfinite(c[0]) && std::isfinite(c[2]); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void OwnersLog(uintptr_t s, uint64_t i, const char* row);
// the game's per-machine checks of 0xCCDF30: 0xCC20F0 (site, i) a machine; 0xCC9E10 (site, i) -> its row (string*);
// 0xCCD4C0 (site, player, i) must be true; 0xCC2960 (site, player, i) must be false
void WhyOne(uintptr_t s, uint64_t i, int player, char* row, int* a, int* b, int* d) {
    using P2 = bool (*)(uintptr_t, uint64_t);
    using P3 = bool (*)(uintptr_t, int, uint64_t);
    using Str = const GStr* (*)(uintptr_t, uint64_t);
    uint8_t* ib = (uint8_t*)GetModuleHandleW(nullptr);
    __try { *a = ((P2)(ib + 0xCC20F0))(s, i); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try {
        const GStr* g = ((Str)(ib + 0xCC9E10))(s, i);
        if (g && g->n < 63) { memcpy(row, g->p, g->n); row[g->n] = 0; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { *b = ((P3)(ib + 0xCCD4C0))(s, player, i); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { *d = ((P3)(ib + 0xCC2960))(s, player, i); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void RunCmd(uintptr_t s, const char* line) {
    char op[16] = "", a[64] = "", b[64] = "";
    float x = 0, y = 0, z = 0, w = 0;
    if (sscanf_s(line, "%15s", op, (unsigned)sizeof op) != 1 || op[0] == '#') return;
    if (!strcmp(op, "owners")) { OwnersLog(s, UINT64_MAX, nullptr); return; }
    if (!strcmp(op, "antitip")) { kit::stable::Cmd(s, line); return; }
    if (!strcmp(op, "why")) {                            // the game's checks in its "which is yours" (0xCCDF30), per machine
        const int player = At<int>(s + 0x153B4);
        int* seat = At<int*>(s + 0x153B8);
        for (uint64_t i = 0, c = Count(s); i < c; i++) {
            uintptr_t m = Mach(s, i); if (!m) continue;
            int a = -1, b = -1, d = -1; char r[64] = "?";
            WhyOne(s, i, player, r, &a, &b, &d);
            Log("cmd: why %3llu %-22s row '%s' machine %d ccd4c0 %d cc2960 %d seat %d", (unsigned long long)i, Name(m).c_str(),
                r, a, b, d, seat ? seat[i] : -9);
        }
        return;
    }
    if (!strcmp(op, "dump")) {
        Log("cmd: dump, tick %u, seat %d, %llu machines", Tick(s), At<int32_t>(s + 0x152EC), (unsigned long long)Count(s));
        for (uint64_t i = 0, c = Count(s); i < c; i++) {
            uintptr_t m = Mach(s, i); if (!m) continue;
            std::string nm; char nb[64] = "?";
            if (SafeName(m, nb, sizeof nb)) nm = nb;
            alignas(32) double ctr[4] = {};
            bool okc = SafeCentre(m, ctr);
            Log("cmd:   %3llu %-24s %s(%.2f, %.2f, %.2f)", (unsigned long long)i, nb, okc ? "" : "?", ctr[0], ctr[1], ctr[2]);
        }
    } else if (!strcmp(op, "put") && sscanf_s(line, "%*s %63s %f %f %f", a, (unsigned)sizeof a, &x, &z, &w) == 4) {
        uint64_t n = ByName(s, a);
        if (n == UINT64_MAX) { Log("cmd: put: no machine %s", a); return; }
        float p[3] = { x, z, w * kPi / 180.0f };
        bool ok = Put(s, n, 0, p, 1);
        Log("cmd: put %s at (%.2f, %.2f) heading %.1f: %s", a, x, z, w, ok ? "done" : "refused");
    } else if (!strcmp(op, "place") && sscanf_s(line, "%*s %63s %f %f %f %f", a, (unsigned)sizeof a, &x, &y, &z, &w) == 5) {
        uint64_t n = ByName(s, a);
        if (n == UINT64_MAX) { Log("cmd: place: no machine %s", a); return; }
        alignas(32) double pos[4] = { x, y, z, z };
        PlaceAt(s, n, pos, w * kPi / 180.0f, nullptr);
        Log("cmd: placed %s at (%.2f, %.2f, %.2f) yaw %.1f", a, x, y, z, w);
    } else if (!strcmp(op, "spawn") && sscanf_s(line, "%*s %63s %63s %f %f", a, (unsigned)sizeof a, b, (unsigned)sizeof b, &x, &z) == 4) {
        size_t al = strlen(a), bl = strlen(b);
        if (al > 15 || bl > 15) { Log("cmd: spawn: names up to 15 letters"); return; }
        alignas(16) uint8_t req[0x100] = {};
        alignas(16) uint8_t res[0x200] = {};
        *(uint8_t**)(req + 0x08) = req + 0x18; *(uint64_t*)(req + 0x10) = al; memcpy(req + 0x18, a, al + 1);
        *(float*)(req + 0x28) = x; *(float*)(req + 0x2C) = z;
        *(uint8_t**)(req + 0x38) = req + 0x48; *(uint64_t*)(req + 0x40) = bl; memcpy(req + 0x48, b, bl + 1);
        req[0x70] = 2;
        SpawnRaw(res, s, req);
        Log("cmd: spawn %s named %s at (%.2f, %.2f): %s", a, b, x, z, ByName(s, b) != UINT64_MAX ? "there" : "refused");
    } else if (!strcmp(op, "peek") && sscanf_s(line, "%*s %63s %63s", a, (unsigned)sizeof a, b, (unsigned)sizeof b) == 2) {
        uint64_t n = ByName(s, a);
        if (n == UINT64_MAX) { Log("cmd: peek: no machine %s", a); return; }
        unsigned off = 0, len = 16;
        if (sscanf_s(b, "%x", &off) != 1) return;
        sscanf_s(line, "%*s %*s %*s %u", &len);
        if (len > 64) len = 64;
        uintptr_t m = Mach(s, n);
        char hex[64 * 3 + 1] = ""; float f = 0;
        for (unsigned i = 0; i < len; i++) snprintf(hex + i * 3, 4, "%02x ", At<uint8_t>(m + off + i));
        memcpy(&f, (const void*)(m + off), 4);
        Log("cmd: peek %s (%p) +0x%X: %s(float %.3f)", a, (void*)m, off, hex, f);
    } else if (!strcmp(op, "ground") && sscanf_s(line, "%*s %f %f", &x, &z) == 2) {
        Log("cmd: ground at (%.2f, %.2f) is %.3f", x, z, Ground(s, x, z));
    } else Log("cmd: not understood: %s", line);
}
void RunCmdSafe(uintptr_t s, const char* l) {
    __try { RunCmd(s, l); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("cmd: failed: %s", l); }
}
void CmdTick(uintptr_t s) {
    if (!g_cmdOk) return;
    if ((int32_t)(g_cmdNext - Tick(s)) > 30) g_cmdNext = Tick(s);    // a new site: its tick count starts again
    if ((int32_t)(Tick(s) - g_cmdNext) < 0) return;
    g_cmdNext = Tick(s) + 30;
    FILE* f = nullptr;
    if (fopen_s(&f, g_cmdPath.c_str(), "rb") || !f) return;
    std::vector<std::string> lines; char buf[256];
    while (fgets(buf, sizeof buf, f)) { buf[strcspn(buf, "\r\n")] = 0; if (buf[0]) lines.push_back(buf); }
    fclose(f);
    std::string done = g_cmdPath.substr(0, g_cmdPath.size() - 3) + "done";
    DeleteFileA(done.c_str()); MoveFileA(g_cmdPath.c_str(), done.c_str());
    for (auto& l : lines) RunCmdSafe(s, l.c_str());
}

// ---- why an order brought nothing, for the spawner (it says so instead of "on its way")
// The spawn's room check 0x101A8F0 (site, const string& kind) -> "this site has no room for another bucket" (bed,
// hopper) or null: a site holds 16 buckets and beds (loaders, excavators, trucks, tippers, trailers, hoppers).
using RoomFn = const char* (*)(uintptr_t site, const GStr* kind);
constexpr uint32_t RVA_ROOM = 0x101A8F0;
RoomFn Room = nullptr;
const char* RoomSafe(uintptr_t s, const char* cls) {
    if (!Room || !cls || !*cls) return nullptr;
    GStr g{ cls, strlen(cls) };
    __try { return Room(s, &g); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
// one of yours of this row out on the site: delivered_row first (a bought attachment), then row or row_N
uint64_t FindOwned(uintptr_t s, const char* row) {
    std::string r = row, d = std::string("delivered_") + row;
    uint64_t c = Count(s), hit = UINT64_MAX;
    for (uint64_t i = 0; i < c; i++) {
        uintptr_t m = Mach(s, i); if (!m) continue;
        std::string nm = Name(m);
        if (nm == d) return i;
        if (hit == UINT64_MAX && IsRow(nm, r)) hit = i;
    }
    return hit;
}
// a pointer to target among obj's first 0x2000 bytes
bool HasPtr(uintptr_t obj, uintptr_t target) {
    __try { for (size_t o = 0; o < 0x2000; o += 8) if (At<uintptr_t>(obj + o) == target) return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
// an attachment on a machine (a bucket on a loader, a box on a hook truck): the two point at each other
bool OnAMachine(uintptr_t s, uintptr_t m) {
    for (uint64_t i = 0, c = Count(s); i < c; i++) {
        uintptr_t x = Mach(s, i);
        if (x && x != m && HasPtr(x, m) && HasPtr(m, x)) return true;
    }
    return false;
}
// An order that brought nothing. kind 0 a machine, 1 an attachment (the game keeps one of each of yours: when yours
// is out on the site, bring that one to you), 2 a trailer or loose box (any number).
void NothingBody(uintptr_t s, const char* row, const char* cls, int kind, char* out, size_t n) {
    if (RoomSafe(s, cls)) { snprintf(out, n, "no room, the site has its 16 buckets and beds"); return; }
    if (kind == 2) return;
    uint64_t i = FindOwned(s, row);
    if (i == UINT64_MAX) {
        // seated, the order goes through the forward station; a site without one needs you on foot
        alignas(32) double at[4] = {};
        Ref r;
        if (!OnFoot(s) && Station && GetRef(s, r)) { at[0] = r.x; at[2] = r.z; if (!Station(s, at, 0)) snprintf(out, n, "get out of the machine first (this site has no forward station)"); }
        return;
    }
    uintptr_t m = Mach(s, i);
    Ref ref;
    if (!GetRef(s, ref)) { snprintf(out, n, "yours is on the site already"); return; }
    alignas(32) double ctr[4] = {};
    double dist = SafeCentre(m, ctr) ? std::hypot(ctr[0] - ref.x, ctr[2] - ref.z) : -1;
    char away[32] = "";
    if (dist >= 0) snprintf(away, sizeof away, ", %.0f m away", dist);
    if (ref.seated && ref.n == i) { snprintf(out, n, "you are in it"); return; }
    if (kind == 1 && OnAMachine(s, m)) { snprintf(out, n, "yours is on a machine already%s", away); return; }
    float ox = 0, oz = 0;
    if (PutNear(s, i, ref, ox, oz)) {
        snprintf(out, n, "yours was on the site: brought to you");
        Log("kit: %s was on the site already (%.0f m away): put down %s at (%.1f, %.1f)", Name(m).c_str(), dist,
            ref.seated ? "beside your machine" : "next to you", ox, oz);
    } else snprintf(out, n, "yours is on the site%s (no free spot near you)", away);
}
// "At the station" when yours of the row is already out on the site: the game keeps one of each of yours and sends no
// second, so yours is put down beside the forward station the way the game delivers there: 0xCC78A0 (site, const
// double pos[4], exclude) -> the forward station nearest pos (any distance; null: the site has none), 0xCC7DC0 (site,
// station, footprint, float* x, float* z, float* yaw) -> a free spot beside it (as the bring's place picker 0xCD8260
// calls them), then the game's put-down (what it carries goes with it). 1 moved, 0 none of yours out there (or no
// room: the spawner says why as usual), -1 it stays (out: why). Not one you sit in, nor an attachment on a machine.
int RestationBody(uintptr_t s, const char* row, const char* cls, int kind, char* out, size_t n) {
    Ref ref;
    const bool haveRef = GetRef(s, ref);
    if (Station && haveRef) {                             // no station: the game's order sent nothing for that
        alignas(32) double at[4] = { ref.x, 0, ref.z, 0 };
        if (!Station(s, at, 0)) { snprintf(out, n, "this site has no forward station (use Bring to me)"); return -1; }
    }
    if (kind == 2 || RoomSafe(s, cls)) return 0;
    uint64_t i = FindOwned(s, row);
    if (i == UINT64_MAX) return 0;
    uintptr_t m = Mach(s, i);
    if (haveRef && ref.seated && ref.n == i) { snprintf(out, n, "you are in it"); return -1; }
    if (kind == 1 && OnAMachine(s, m)) { snprintf(out, n, "yours is on a machine already"); return -1; }
    if (!Station || !Beside) { snprintf(out, n, "yours is on the site already"); return -1; }
    alignas(32) double pos[4] = {};                       // the station nearest you (else nearest the machine)
    if (haveRef) { pos[0] = ref.x; pos[2] = ref.z; }
    else if (!SafeCentre(m, pos)) { snprintf(out, n, "yours is on the site already"); return -1; }
    uintptr_t st = Station(s, pos, 0);
    if (!st) { snprintf(out, n, "this site has no forward station"); return -1; }
    Footprint f;
    float x = 0, z = 0, yaw = 0;
    if (!GetFoot(s, i, f) || !Beside(s, st, &f, &x, &z, &yaw)) { snprintf(out, n, "yours is on the site (no free spot at the station)"); return -1; }
    float p[3] = { x, z, yaw };
    if (!Put(s, i, 0, p, 1)) { snprintf(out, n, "yours is on the site (the game would not move it)"); return -1; }
    Log("kit: %s was out on the site: put down at the forward station (%.1f, %.1f)", Name(m).c_str(), x, z);
    return 1;
}
// ---- the game's send-back (the forward station board's "Send back"): 0x1040270 (site, const string& row, string* why)
// -> the machine's number, -1 not sent, -2 asked of the host. Its lookup of the row (0xCCDF30) knows the mods' rows
// (kit CAT_CMP). Asked first, so the spawner can say why: which of yours (0xCCDF30 (site, player, row) -> machine or -1)
// and the game's refusal (0x10294F0 (site, player, machine) -> "it is not yours on the site", ... or null).
using FindMineFn = int (*)(uintptr_t site, int player, const GStr* row);
using SendCheckFn = const char* (*)(uintptr_t site, int player, int machine);
using SendBackFn = int (*)(uintptr_t site, const GStr* row, void* why);
constexpr uint32_t RVA_FINDMINE = 0xCCDF30, RVA_SENDCHECK = 0x10294F0, RVA_SENDBACK = 0x1040270;
FindMineFn FindMine = nullptr; SendCheckFn SendCheck = nullptr; SendBackFn SendBackGame = nullptr;
bool IsOwned(uintptr_t s, const char* row);
bool Claim(uintptr_t s, uint64_t i);
void OwnersLog(uintptr_t s, uint64_t i, const char* row);
bool SendBackBody(uintptr_t s, const char* row, char* out, size_t n) {
    GStr g{ row, strlen(row) };
    int player = At<int>(s + 0x153B4);
    int i = FindMine(s, player, &g);
    if (i < 0 && IsOwned(s, row)) {                      // yours, spawned without the game's owner bytes: claim it
        uint64_t k = FindOwned(s, row);
        if (k != UINT64_MAX) { Claim(s, k); i = FindMine(s, player, &g); }
        if (i < 0) OwnersLog(s, k, row);
    }
    if (i < 0) { snprintf(out, n, "none of yours is on the site"); return false; }
    Ref ref;
    if (GetRef(s, ref) && ref.seated && ref.n == (uint64_t)i) { snprintf(out, n, "get out of it first"); return false; }
    if (const char* why = SendCheck(s, player, i)) { snprintf(out, n, "not sent back: %s", why); return false; }
    std::string nm = Name(Mach(s, (uint64_t)i));
    int r = SendBackGame(s, &g, nullptr);
    if (r == -2) { snprintf(out, n, "asked the host to send it back"); return true; }
    if (r < 0) { snprintf(out, n, "the game would not send it back"); return false; }
    snprintf(out, n, "sent back to your depot");
    Log("kit: %s (%s) sent back", nm.c_str(), row);
    return true;
}

// ---- another one of a row, as many as you like ("Bring to me" again when yours is already beside you). The game keeps
// one of each of yours, so the next is spawned the way the kit spawns its trailers: the row's class named <row>_<N> (the
// first free N; the name fits the request's 15 letters), the mods' files picked by that name as for one loaded from a
// save, then put down next to you (or beside your machine) and made yours. 1 spawned (made = its name), 0 not asked for
// (none of yours out, or yours is not near you: bring that one first), -1 not spawned (out: why).
constexpr double kNearYou = 30.0;
int SpawnBeside(uintptr_t s, const char* row, const char* cls, const Ref& ref, bool rowName, char* made, size_t mn, char* out, size_t n);
int AnotherBody(uintptr_t s, const char* row, const char* cls, char* made, size_t mn, char* out, size_t n) {
    uint64_t i = FindOwned(s, row);
    if (i == UINT64_MAX) return 0;
    Ref ref;
    if (!GetRef(s, ref)) return 0;
    alignas(32) double c[4] = {};
    const bool inIt = ref.seated && ref.n == i;
    if (!inIt && (!SafeCentre(Mach(s, i), c) || std::hypot(c[0] - ref.x, c[2] - ref.z) > kNearYou)) return 0;
    return SpawnBeside(s, row, cls, ref, false, made, mn, out, n);
}
// a new one of the row spawned the way the kit spawns its trailers (the row's class, the mods' files picked by its
// name as for one loaded from a save), put down next to you or beside your machine and made yours. Named the row itself
// when rowName and that is free, else <row>_<N> (the first free N; the request takes 15 letters). 1 (made = its name),
// -1 (out: why)
int SpawnBeside(uintptr_t s, const char* row, const char* cls, const Ref& ref, bool rowName, char* made, size_t mn, char* out, size_t n) {
    size_t clen = cls ? strlen(cls) : 0;
    if (!clen || clen > 15) { snprintf(out, n, "yours is here already"); return -1; }
    if (RoomSafe(s, cls)) { snprintf(out, n, "no room, the site has its 16 buckets and beds"); return -1; }
    char name[16] = "";
    if (rowName && strlen(row) <= 15 && ByName(s, row) == UINT64_MAX) snprintf(name, sizeof name, "%s", row);
    for (int k = 2; k < 100 && !*name; k++) {
        char t[64];
        int len = snprintf(t, sizeof t, "%s_%d", row, k);
        if (len < 0 || len > 15) break;
        if (ByName(s, t) == UINT64_MAX) memcpy(name, t, (size_t)len + 1);
    }
    if (!*name) { snprintf(out, n, "no name left for another one (the game takes 15 letters)"); return -1; }
    const size_t len = strlen(name);
    float side = 6.0f;
    if (ref.seated) { Footprint v; if (GetFoot(s, ref.n, v)) side += v.Radius(); }
    float rx = std::cos(ref.yaw), rz = -std::sin(ref.yaw);
    alignas(16) uint8_t req[0x100] = {};
    alignas(16) uint8_t res[0x200] = {};
    *(uint8_t**)(req + 0x08) = req + 0x18; *(uint64_t*)(req + 0x10) = clen; memcpy(req + 0x18, cls, clen + 1);
    *(float*)(req + 0x28) = (float)ref.x + rx * side;
    *(float*)(req + 0x2C) = (float)ref.z + rz * side;
    *(uint8_t**)(req + 0x38) = req + 0x48; *(uint64_t*)(req + 0x40) = len; memcpy(req + 0x48, name, len + 1);
    req[0x70] = 2;
    Spawn(res, s, req);                                  // the limit as mod_loader.ini has it
    uint64_t k = ByName(s, name);
    if (k == UINT64_MAX) { snprintf(out, n, "the game would not spawn it (the game's log says why)"); Log("kit: %s (a %s) not spawned: the game refused it", name, cls); return -1; }
    float ox = 0, oz = 0;
    if (PutNear(s, k, ref, ox, oz)) Log("kit: %s spawned as %s, put down %s at (%.1f, %.1f)", row, name, ref.seated ? "beside your machine" : "next to you", ox, oz);
    else Log("kit: %s spawned as %s, stays where it appeared (no free spot near you)", row, name);
    Claim(s, k);
    snprintf(made, mn, "%s", name);
    return 1;
}
// "Bring to me" while you sit in a machine. The game refuses its own order then ("step out of the seat first", the one
// to the station too), so the kit brings it: yours of the row out on the site is put down beside your machine, else a
// new one is spawned there and made yours, as the game's order would. 1 done (out: what happened, made: a new one's
// name), 0 you are on foot (the game's order), -1 not done (out: why)
int SeatedBody(uintptr_t s, const char* row, const char* cls, int kind, char* made, size_t mn, char* out, size_t n) {
    if (OnFoot(s)) return 0;
    Ref ref;
    if (!GetRef(s, ref) || !ref.seated) return 0;
    uint64_t i = FindOwned(s, row);
    if (i != UINT64_MAX) {
        uintptr_t m = Mach(s, i);
        if (ref.n == i) { snprintf(out, n, "you are in it"); return -1; }
        if (kind == 1 && OnAMachine(s, m)) { snprintf(out, n, "yours is on a machine already"); return -1; }
        float ox = 0, oz = 0;
        if (!PutNear(s, i, ref, ox, oz)) { snprintf(out, n, "yours is on the site (no free spot beside your machine)"); return -1; }
        Log("kit: %s was on the site: put down beside %s at (%.1f, %.1f)", Name(m).c_str(), Name(ref.m).c_str(), ox, oz);
        snprintf(out, n, "yours was on the site \xC2\xB7 beside you now");
        return 1;
    }
    const int r = SpawnBeside(s, row, cls, ref, true, made, mn, out, n);
    if (r > 0) snprintf(out, n, "brought beside you");
    return r;
}
// ---- yours: the site's owned set, a std::set<std::string> of catalog rows at site+0x11348 (header +0x11350, count
// +0x11370): what the forward station's board lists under YOURS (bring out, send back) and the site's save keeps.
// 0xCCB230 (site, const string& row, bool announce, int player) makes a row yours (a catalog row the game ships; quiet
// with announce 0, player -1); 0x12E3EA0 (set, ptr, len) finds a row (-> the header when not there). The game takes a
// row out of the set as at 0x12FECC3: 0x1B35EF0 (node, header) unlinks the node, 0x1AF9CD0 destroys its name (+0x20),
// 0x1B43BE0 frees the node (0x40 bytes), the count goes down.
using OwnFn = void (*)(uintptr_t site, const GStr* row, bool announce, int player);
using SetFindFn = uintptr_t (*)(uintptr_t set, const char* p, uint64_t n);
using UnlinkFn = uintptr_t (*)(uintptr_t node, uintptr_t header);
using StrDtorFn = void (*)(uintptr_t str);
constexpr uint32_t RVA_OWN = 0xCCB230, RVA_SETFIND = 0x12E3EA0, RVA_UNLINK = 0x1B35EF0, RVA_STRDTOR = 0x1AF9CD0;
constexpr uintptr_t O_OWNED = 0x11348;
OwnFn OwnGame = nullptr; SetFindFn SetFind = nullptr; UnlinkFn Unlink = nullptr; StrDtorFn StrDtor = nullptr;
bool IsOwned(uintptr_t s, const char* row) { return SetFind(s + O_OWNED, row, strlen(row)) != s + O_OWNED + 8; }
bool OwnBody(uintptr_t s, const char* row) {
    if (IsOwned(s, row)) return true;
    GStr g{ row, strlen(row) };
    OwnGame(s, &g, false, -1);
    bool ok = IsOwned(s, row);
    Log(ok ? "kit: %s is yours now (the forward station's board lists it)" : "kit: %s could not be made yours (the game does not ship it)", row);
    return ok;
}
bool Unown(uintptr_t s, const char* row) {
    const uintptr_t head = s + O_OWNED + 8, node = SetFind(s + O_OWNED, row, strlen(row));
    if (node == head || !node) return false;
    uintptr_t z = Unlink(node, head);
    StrDtor(z + 0x20);
    Free((void*)z, 0x40);
    *(uint64_t*)(s + O_OWNED + 0x28) -= 1;
    return true;
}
// A machine the game counts as yours on the site: per machine index, state [site+0x15650][i] == 2 and owner
// [site+0x15668][i] == player + 1 (0xCCA5D0, which finds yours of a row past the stock 40; the spawn 0x102DDD0 sets
// the state from its order, 0x1029EF0 the owner). The kit's spawns of mods' rows come without them, so the game's
// send-back (and the board) did not see them as yours: Claim sets both (in bounds of the two byte vectors).
bool Claim(uintptr_t s, uint64_t i) {
    const int player = At<int>(s + 0x153B4);
    uint8_t *st = At<uint8_t*>(s + 0x15650), *ste = At<uint8_t*>(s + 0x15658);
    uint8_t *ow = At<uint8_t*>(s + 0x15668), *owe = At<uint8_t*>(s + 0x15670);
    if (!st || !ow || ste < st || owe < ow || i >= (uint64_t)(ste - st) || i >= (uint64_t)(owe - ow) || player < 0 || player > 250) {
        Log("kit: machine %llu (%s) not claimed: state bytes %lld, owner bytes %lld, player %d", (unsigned long long)i,
            Name(Mach(s, i)).c_str(), st ? (long long)(ste - st) : -1, ow ? (long long)(owe - ow) : -1, player);
        return false;
    }
    if (st[i] != 2 || ow[i] != (uint8_t)(player + 1)) {
        Log("kit: %s made yours on the site (state %u -> 2, owner %u -> %d)", Name(Mach(s, i)).c_str(), st[i], ow[i], player + 1);
        st[i] = 2; ow[i] = (uint8_t)(player + 1);
    }
    // what the game hung on it at spawn (a hook truck's body, <name>_tipper, seated in its hook) is yours with it: the
    // save keeps a machine with no owner only while it rides on one ("its player gone: set it down first")
    uintptr_t m = Mach(s, i);
    const std::string nm = Name(m);
    for (uint64_t j = 0, c = Count(s); m && !nm.empty() && j < c; j++) {
        uintptr_t x = Mach(s, j);
        if (!x || j == i || j >= (uint64_t)(ste - st) || j >= (uint64_t)(owe - ow)) continue;
        if (st[j] == 2 && ow[j] == (uint8_t)(player + 1)) continue;
        const std::string o = Name(x);
        if (o.size() <= nm.size() + 1 || o.compare(0, nm.size(), nm) != 0 || o[nm.size()] != '_') continue;
        if (o[nm.size() + 1] >= '0' && o[nm.size() + 1] <= '9') continue;         // dozer_2: a machine of its own
        if (!HasPtr(x, m) || !HasPtr(m, x)) continue;                          // dozer_large: not on it
        Log("kit: %s (on %s) made yours with it", o.c_str(), nm.c_str());
        st[j] = 2; ow[j] = (uint8_t)(player + 1);
    }
    return true;
}
// every 10 s: what rides on a machine of yours (a hook truck's body) is yours too, also in saves from before this
uint32_t g_sweepAt = 0;
void SweepBody(uintptr_t s) {
    const uint32_t t = Tick(s);
    if ((uint32_t)(t - g_sweepAt) < 600) return;          // (a site loaded at an earlier tick sweeps at once)
    g_sweepAt = t;
    const int player = At<int>(s + 0x153B4);
    uint8_t *st = At<uint8_t*>(s + 0x15650), *ste = At<uint8_t*>(s + 0x15658);
    uint8_t *ow = At<uint8_t*>(s + 0x15668), *owe = At<uint8_t*>(s + 0x15670);
    if (!st || !ow || ste < st || owe < ow || player < 0 || player > 250) return;
    const uint64_t c = std::min<uint64_t>(Count(s), (uint64_t)std::min(ste - st, owe - ow));
    for (uint64_t i = 0; i < c; i++) if (st[i] == 2 && ow[i] == (uint8_t)(player + 1) && Mach(s, i)) Claim(s, i);
}
// what the game's ownership bytes say, for a send-back that found none of yours (and the "owners" test verb)
void OwnersLog(uintptr_t s, uint64_t k, const char* row) {
    const int player = At<int>(s + 0x153B4);
    uint8_t *st = At<uint8_t*>(s + 0x15650), *ste = At<uint8_t*>(s + 0x15658);
    uint8_t *ow = At<uint8_t*>(s + 0x15668), *owe = At<uint8_t*>(s + 0x15670);
    long long ns = st ? (long long)(ste - st) : -1, no = ow ? (long long)(owe - ow) : -1;
    Log("kit: owners for %s: player %d, %llu machines, state bytes %lld, owner bytes %lld, machine %lld", row ? row : "-",
        player, (unsigned long long)Count(s), ns, no, k == UINT64_MAX ? -1LL : (long long)k);
    for (uint64_t i = 0, c = Count(s); i < c; i++) {
        uintptr_t m = Mach(s, i); if (!m) continue;
        Log("kit:   %3llu %-24s state %d owner %d", (unsigned long long)i, Name(m).c_str(),
            (long long)i < ns ? st[i] : -1, (long long)i < no ? ow[i] : -1);
    }
}
// the spawner's Remove: yours of this row on the site goes back (the game's send-back), then the row is no longer
// yours (off the board; the site's next save keeps it so). One spawned before it was yours is made yours first, so
// the game sends it back.
bool RemoveBody(uintptr_t s, const char* row, char* out, size_t n) {
    GStr g{ row, strlen(row) };
    const int player = At<int>(s + 0x153B4);
    const bool was = IsOwned(s, row);
    bool tmp = false;
    int i = FindMine(s, player, &g);
    if (i < 0) {                                         // one spawned before the spawner made them yours
        uint64_t k = FindOwned(s, row);
        if (k != UINT64_MAX) {
            if (!was) tmp = OwnBody(s, row);
            Claim(s, k);
            i = FindMine(s, player, &g);
        }
    }
    auto undo = [&] { if (tmp) Unown(s, row); };
    if (i >= 0) {
        Ref ref;
        if (GetRef(s, ref) && ref.seated && ref.n == (uint64_t)i) { undo(); snprintf(out, n, "get out of it first"); return false; }
        if (const char* why = SendCheck(s, player, i)) { undo(); snprintf(out, n, "not removed: %s", why); return false; }
        std::string nm = Name(Mach(s, (uint64_t)i));
        int r = SendBackGame(s, &g, nullptr);
        if (r == -2) { snprintf(out, n, "asked the host to send it back (only the host can remove machines)"); return false; }
        if (r < 0) { undo(); snprintf(out, n, "the game would not take it off the site"); return false; }
        Log("kit: %s (%s) sent back to be removed", nm.c_str(), row);
    }
    bool gone = Unown(s, row);
    if (i < 0 && !gone) { snprintf(out, n, "none on the site and not yours"); return false; }
    snprintf(out, n, i >= 0 ? "removed: off the site and no longer yours" : "no longer yours (off the board)");
    Log("kit: %s is no longer yours (removed with the spawner)", row);
    return true;
}
}  // namespace kbr

bool kit::bring::SendBack(std::uintptr_t site, const char* row, char* out, std::size_t n) {
    snprintf(out, n, "send back is not available in this game build");
    if (!kbr::g_ok || !site || !row || !kbr::SendBackGame) return false;
    __try { return kbr::SendBackBody(site, row, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { snprintf(out, n, "send back failed"); return false; }
}

int kit::bring::Restation(std::uintptr_t site, const char* row, const char* cls, int kind, char* out, std::size_t n) {
    if (!kbr::g_ok || !site || !row || !kbr::SendBackGame) return 0;
    __try { return kbr::RestationBody(site, row, cls, kind, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int kit::bring::Another(std::uintptr_t site, const char* row, const char* cls, char* made, std::size_t mn, char* out, std::size_t n) {
    if (!kbr::g_ok || !site || !row) return 0;
    __try { return kbr::AnotherBody(site, row, cls, made, mn, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { snprintf(out, n, "spawning another one failed"); return -1; }
}
int kit::bring::Seated(std::uintptr_t site, const char* row, const char* cls, int kind, char* made, std::size_t mn, char* out, std::size_t n) {
    if (!kbr::g_ok || !site || !row) return 0;
    __try { return kbr::SeatedBody(site, row, cls, kind, made, mn, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { snprintf(out, n, "bringing it failed"); return -1; }
}
bool kit::bring::Own(std::uintptr_t site, const char* row) {
    if (!kbr::g_ok || !site || !row || !kbr::OwnGame) return false;
    __try { return kbr::OwnBody(site, row); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void kit::bring::Claim(std::uintptr_t site, std::uint64_t from, std::uint64_t to) {
    if (!kbr::g_ok || !site) return;
    __try { for (std::uint64_t i = from; i < to; i++) kbr::Claim(site, i); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
bool kit::bring::ClaimRow(std::uintptr_t site, const char* row) {
    if (!kbr::g_ok || !site || !row) return false;
    __try { std::uint64_t k = kbr::FindOwned(site, row); return k != UINT64_MAX && kbr::Claim(site, k); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool kit::bring::Disown(std::uintptr_t site, const char* row) {
    if (!kbr::g_ok || !site || !row || !kbr::SetFind) return false;
    __try { return kbr::Unown(site, row); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool kit::bring::Owned(std::uintptr_t site, const char* row) {
    if (!kbr::g_ok || !site || !row || !kbr::SetFind) return false;
    __try { return kbr::IsOwned(site, row); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool kit::bring::Remove(std::uintptr_t site, const char* row, char* out, std::size_t n) {
    snprintf(out, n, "remove is not available in this game build");
    if (!kbr::g_ok || !site || !row || !kbr::SendBackGame || !kbr::OwnGame) return false;
    __try { return kbr::RemoveBody(site, row, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { snprintf(out, n, "remove failed"); return false; }
}
std::uint64_t kit::bring::Machines(std::uintptr_t site) {
    if (!kbr::g_ok || !site) return UINT64_MAX;
    __try { return kbr::Count(site); } __except (EXCEPTION_EXECUTE_HANDLER) { return UINT64_MAX; }
}
void kit::bring::Nothing(std::uintptr_t site, const char* row, const char* cls, int kind, char* out, std::size_t n) {
    snprintf(out, n, "the game did not send it (its note at the top says why)");
    if (!kbr::g_ok || !site || !row) return;
    __try { kbr::NothingBody(site, row, cls, kind, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

extern "C" uint32_t KitBeforeOrder(std::uintptr_t site, const char* row, uint32_t flags) {
    if (!kbr::g_ok || !site || !row) return flags;
    __try { return kbr::BeforeOrderBody(site, row, flags); } __except (EXCEPTION_EXECUTE_HANDLER) { return flags; }
}
extern "C" void KitSpawnTrailer(std::uintptr_t site, const char* row, const char* cls) {
    if (!kbr::g_ok || !site || !row || !cls) return;
    __try { kbr::SpawnTrailerBody(site, row, cls); } __except (EXCEPTION_EXECUTE_HANDLER) { kbr::Log("kit: spawning %s failed", row); }
}
extern "C" void KitSpawnLooseBox(std::uintptr_t site, const char* row) {
    if (!kbr::g_ok || !site || !row) return;
    __try { kbr::SpawnBoxBody(site, row); } __except (EXCEPTION_EXECUTE_HANDLER) { kbr::Log("kit: spawning %s failed", row); }
}

// ---- the row of a machine. For every machine the game keeps a record whose first field is the row it came from;
// 0xCC9E10 returns it. For a kit variant (a machine whose spec is a mod's, named dozer_large) that record holds
// the base class (dozer): the game's own "find yours" (0xCCDF30), send-back, the board's "on the site" and the
// owned list then never match the mod's row. KitRowOf answers the mod row for those machines, by name.
namespace kbr {
struct LStr { const char* p; uint64_t n; uint64_t cap; uint64_t pad; };   // a libstdc++ string, as the game's
struct ModRow { char name[64]; size_t len; LStr s; };
ModRow* g_modRows = nullptr; size_t g_modRowCount = 0;
using RowOfFn = const LStr* (*)(uintptr_t site, uint64_t i);
RowOfFn RowOfGame = nullptr;
constexpr uint32_t RVA_ROWOF = 0xCC9E10;

bool NameIsRow(const char* nm, size_t n, const ModRow& r) {   // IsRow on raw chars
    if (n < r.len || memcmp(nm, r.name, r.len)) return false;
    if (n == r.len) return true;
    if (nm[r.len] != '_' || n == r.len + 1) return false;
    for (size_t i = r.len + 1; i < n; i++) if (nm[i] < '0' || nm[i] > '9') return false;
    return true;
}
const LStr* ModRowOf(uintptr_t s, uint64_t i, const LStr* game) {
    uintptr_t m = Mach(s, i);
    if (!m) return game;
    GStr g = At<GStr>(m + 8);
    if (!g.p || !g.n || g.n >= 64) return game;
    for (size_t k = 0; k < g_modRowCount; k++) {
        const ModRow& r = g_modRows[k];
        if (!NameIsRow(g.p, (size_t)g.n, r)) continue;
        if (game && game->n == r.len && game->p && !memcmp(game->p, r.name, r.len)) return game;
        return &r.s;
    }
    return game;
}
}

extern "C" const void* KitRowOf(std::uintptr_t site, std::uint64_t i) {
    const kbr::LStr* game = kbr::RowOfGame(site, i);
    __try { return kbr::ModRowOf(site, i, game); } __except (EXCEPTION_EXECUTE_HANDLER) { return game; }
}

bool kit::bring::SetModRows(std::uint8_t* ib, const char* const* rows, std::size_t n) {
    using namespace kbr;
    if (memcmp(ib + RVA_ROWOF, "\x57\x56\x53\x48\x83\xEC\x20\x48\x8B\x81\xE0\x4E\x01\x00", 14)) return false;
    RowOfGame = (RowOfFn)(ib + RVA_ROWOF);
    g_modRows = new ModRow[n ? n : 1]();          // never freed: the game holds pointers into it
    size_t k = 0;
    for (size_t j = 0; j < n; j++) {
        size_t len = strlen(rows[j]);
        if (!len || len >= sizeof g_modRows[k].name) continue;
        ModRow& r = g_modRows[k++];
        memcpy(r.name, rows[j], len); r.len = len;
        r.s.p = r.name; r.s.n = len; r.s.cap = len;
    }
    g_modRowCount = k;
    return true;
}

bool kit::bring::Init(std::uint8_t* ib, std::uint8_t* flag, LogFn log) {
    using namespace kbr;
    kbr::Log = log ? log : NoLog;
    kbr::g_flag = flag;
    kbr::Foot = (FootFn)(ib + RVA_FOOT); kbr::Ring = (RingFn)(ib + RVA_RING); kbr::Put = (PutFn)(ib + RVA_PUT);
    kbr::Spawn = (SpawnFn)(ib + RVA_SPAWN); kbr::Centre = (CentreFn)(ib + RVA_CENTRE); kbr::Rot = (RotFn)(ib + RVA_ROT);
    kbr::Free = (FreeFn)(ib + RVA_FREE);
    if (!memcmp(ib + kbr::RVA_FINDMINE, "\x41\x57\x41\x56\x41\x55\x41\x54\x55\x57\x56\x53\x48\x83\xEC\x58", 16) &&
        !memcmp(ib + kbr::RVA_SENDBACK, "\x55\x57\x56\x53\x48\x83\xEC\x48\x48\x89\xD7", 11) &&
        !memcmp(ib + kbr::RVA_SENDCHECK, "\x53\x48\x83\xEC\x30\x48\x8B\x81\xE8\x4E\x01\x00", 12)) {
        kbr::FindMine = (kbr::FindMineFn)(ib + kbr::RVA_FINDMINE); kbr::SendCheck = (kbr::SendCheckFn)(ib + kbr::RVA_SENDCHECK);
        kbr::SendBackGame = (kbr::SendBackFn)(ib + kbr::RVA_SENDBACK);
    }
    if (!memcmp(ib + kbr::RVA_OWN, "\x41\x57\x41\x56\x41\x55\x41\x54\x55\x57\x56\x53\x48\x81\xEC\x28\x01\x00\x00", 19) &&
        !memcmp(ib + kbr::RVA_SETFIND, "\x41\x55\x41\x54\x55\x57\x56\x53\x48\x83\xEC\x28\x48\x8B\x71\x10", 16) &&
        !memcmp(ib + kbr::RVA_UNLINK, "\x53\x4C\x8B\x51\x10\x4C\x8B\x49\x18\x49\x89\xCB", 12) &&
        !memcmp(ib + kbr::RVA_STRDTOR, "\x48\x8B\x01\x48\x83\xC1\x10\x48\x39\xC8", 10) &&
        !memcmp(ib + 0xCCB2C9, "\x48\x8D\xAE\x48\x13\x01\x00", 7) &&            // the set at site+0x11348
        !memcmp(ib + 0x12FECE9, "\x48\x83\xAB\x70\x13\x01\x00\x01", 8)) {      // its count at +0x11370
        kbr::OwnGame = (kbr::OwnFn)(ib + kbr::RVA_OWN); kbr::SetFind = (kbr::SetFindFn)(ib + kbr::RVA_SETFIND);
        kbr::Unlink = (kbr::UnlinkFn)(ib + kbr::RVA_UNLINK); kbr::StrDtor = (kbr::StrDtorFn)(ib + kbr::RVA_STRDTOR);
    } else
        kbr::Log("kit: the game's owned list is not what was expected: the spawner cannot make machines yours or remove them");
    kbr::Room = !memcmp(ib + kbr::RVA_ROOM, "\x55\x57\x56\x53\x48\x83\xEC\x48\x48\x8B\x42\x08\x48\x89\xD7\x48\x89\xCE", 18)
                ? (kbr::RoomFn)(ib + kbr::RVA_ROOM) : nullptr;
    struct Head { uint32_t rva; const char* hex; };
    static const Head heads[] = {           // the routines must be what this was written against
        { RVA_FOOT, "4157415641554154555756534881ec48" }, { RVA_RING, "4154555756534881ecb0000000" },
        { RVA_PUT, "555756534881ece8000000" }, { RVA_SPAWN, "4157415641554154555756534881ec08" },
        { RVA_CENTRE, "56534883ec58" }, { RVA_ROT, "4883ec78" }, { RVA_FREE, "e9dbffffff" } };
    bool ok = flag != nullptr;
    for (auto& h : heads) {
        size_t n = strlen(h.hex) / 2;
        for (size_t i = 0; ok && i < n; i++) {
            unsigned v = 0; sscanf_s(h.hex + 2 * i, "%2x", &v);
            ok = ib[h.rva + i] == (uint8_t)v;
        }
    }
    kbr::g_ok = ok;
    kbr::FootMode = !memcmp(ib + RVA_FOOTMODE, "\x48\x83\xEC\x38\x49\x89\xCA\x83\xB9\xF0\x52\x01\x00\x02", 14)
                    ? (FootModeFn)(ib + RVA_FOOTMODE) : nullptr;
    if (!kbr::FootMode) kbr::Log("kit: the game's on-foot test is not what was expected: control mode +0x152F0 is read instead");
    if (ok && !memcmp(ib + RVA_STATION, "\x41\x54\x55\x57\x56\x53\x48\x83\xEC\x10", 10) &&
        !memcmp(ib + RVA_BESIDE, "\x57\x56\x53\x48\x81\xEC\xB0\x00\x00\x00", 10) &&
        !memcmp(ib + 0xCD83D2, "\xE8", 1) && !memcmp(ib + 0xCD8407, "\xE8", 1)) {
        kbr::Station = (StationFn)(ib + RVA_STATION); kbr::Beside = (BesideFn)(ib + RVA_BESIDE);
    } else kbr::Log("kit: the game's forward-station place picker is not what was expected: \"At the station\" leaves yours where it is");
    kbr::PlaceAt = (PlaceAtFn)(ib + RVA_PLACEAT); kbr::Ground = (GroundFn)(ib + RVA_GROUND);
    kbr::g_cmdOk = ok && !memcmp(ib + RVA_PLACEAT, "\x41\x57\x41\x56\x41\x55\x41\x54\x55\x57\x56\x53\x48\x81\xEC\x78", 16)
                   && !memcmp(ib + RVA_GROUND, "\xC5\xD8\x57\xE4\x44\x8B\x81\x18\x2B\x00\x00", 11);
    {
        char exe[MAX_PATH] = ""; GetModuleFileNameA(nullptr, exe, MAX_PATH);
        std::string d = exe; d = d.substr(0, d.find_last_of("\\/") + 1);
        kbr::g_cmdPath = d + "mods\\kit_cmd.txt";
    }
    return ok;
}
bool kit::bring::Where(std::uintptr_t site, double& x, double& z, std::uintptr_t& driven) {
    if (!kbr::g_ok || !site) return false;
    __try {
        kbr::Ref r;
        if (!kbr::GetRef(site, r)) return false;
        x = r.x; z = r.z; driven = r.seated ? r.m : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void kit::bring::Tick(std::uintptr_t site) {
    if (!kbr::g_ok || !site) return;
    __try { kbr::TickBody(site); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { kbr::CmdTick(site); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { kbr::SweepBody(site); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

extern "C" void KitBringFrame(std::uintptr_t site) {
    kit::bring::Tick(site);
    kit::models::TailgateKey(site);                     // the tailgate lock key in hook trucks (kit_models.cpp)
}
