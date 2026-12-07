// Roll help for heavy machines. A [[catalog]] row with anti_tip = true (mods/heavy_haul's tractor and trailers,
// mods/dump_truck's truck) gets its rollovers eased: a full bed on a narrow track tips the game's physics on a
// small bump, so just before each physics step the loader does two things for those machines:
//   1. The bed carries its load. The game's loose material is its own simulation and pushes on the bed body with
//      its whole weight, but the bed body itself is light (a 2.6 t tub under 40-80 t), so the joints to the frame
//      never quite hold it and the frame sags and creeps over, worst with the bed up. The bed body is given the
//      load's mass with its gravity scaled down by as much, so it still weighs what it did. Put back as it empties.
//   2. A roll that goes further over than the ground under the machine leans is slowed and turned back, like a lower
//      centre of mass and a stiff anti-roll bar, harder the heavier the load:
//   - the whole machine turns as one piece: frame, bed, tailgate, and a box a hook truck carries
//   - measured against the ground under the machine (the game's ground height either side), so on a side slope
//     with all wheels down it does nothing; it only acts once one side comes up
//   - nothing in the first few degrees (bumps, suspension), then more the further over it goes
//   - only ever back toward level, and it never adds speed toward the ground
//   - fades out from 30 to 45 degrees of real lean, so a machine driven across a slope that steep still goes over
// anti_tip_strength = <number> scales the roll help (1 = normal, 0.5 half, 2 twice).
//
// Game build 0.1.0 9b728dc85f75. Site S: machines vector<Machine*> S+0x14EE0, name std::string at Machine+8,
// position by vtable slot 22. Jolt (double precision): physics system [[S+0x48E8]+0x38]; its body manager
// [phys+0xD8] = { count, cap, Body** } (index = id & 0x7FFFFF, odd pointer = free slot). Body: position double3 +0,
// rotation quat (x, y, z, w) +0x20, MotionProperties* +0x58, id +0x80, motion type +0x88 (2 = dynamic).
// MotionProperties: linear velocity float3 +0, angular velocity float3 +0x10, inverse inertia diagonal +0x20,
// inverse mass +0x58, gravity factor +0x6C, index in the active bodies +0x70 (0xFFFFFFFF asleep). A machine's
// bodies: the u32 fields of the machine object that name dynamic bodies within 8 m of it; the heaviest is its frame
// (found once per machine, logged).
#include "kit_stable.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace kit::stable {
namespace {
using std::uintptr_t;
using std::uint32_t;
std::uint8_t* g_ib = nullptr;
LogFn Log = nullptr;

using GroundFn = float (*)(uintptr_t site, float x, float z);
using PosFn = void* (*)(double* out, uintptr_t m);
constexpr uint32_t RVA_GROUND = 0xC97BB0;
GroundFn Ground = nullptr;

struct Row { std::string row; float k; };
std::vector<Row> g_rows;
struct GStr { const char* p; std::uint64_t n; };
template <class T> T At(uintptr_t a) { return *(const T*)a; }

// tuning (kit_cmd "antitip set ..."), degrees and per second
struct Tune {
    float db0 = 3, db1 = 9;       // relative lean (to the ground): nothing below db0, full help from db1
    float kp = 2.5f;              // the roll back: rad/s per radian past db0
    float amax = 0.45f;           // how much of the extra roll goes each step (at 60 steps a second)
    float fade0 = 30, fade1 = 45; // real lean: full help to fade0, none from fade1
    float loadk = 2;              // how much the load in the bed counts (0 = only the machine's own bodies)
    float heavyk = 1;             // how much of the load's mass the bed body carries (0 = the game's light bed)
    bool on = true, log = false;
} g_t;

// found on the game thread
// a machine's bodies: its frame (the heaviest) and the rest it names (a trailer's bed and tailgate, a hook truck's arm)
constexpr int kMaxOwn = 8, kMaxGroup = 16;
struct Mine { uintptr_t m = 0; std::string name; uint32_t off = 0, id = 0; float mass = 0, k = 1;
              uint32_t offs[kMaxOwn] = {}; int nOff = 0; bool rider = false; };
std::vector<Mine> g_mine;
// handed to the step: the frame and every body that rolls with it (its own, and a box it carries)
struct Live { uint32_t id; float k, ground; char name[32]; ULONGLONG logAt; float kick;
              uint32_t ids[kMaxGroup]; int n; float mass, load; int trace;
              uint32_t bed[2]; float bedLoad[2]; };
std::vector<Live> g_live;
uintptr_t g_phys = 0;
SRWLOCK g_lock = SRWLOCK_INIT;
char g_kickName[32] = ""; float g_kick = 0;

bool NameOf(uintptr_t m, std::string& out) {
    __try {
        GStr g = At<GStr>(m + 8);
        if (!g.p || g.n == 0 || g.n > 60) return false;
        out.assign(g.p, (size_t)g.n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
float RowK(const std::string& n) {
    for (auto& r : g_rows) {
        size_t L = r.row.size();
        if (n.size() >= L && !n.compare(0, L, r.row) && (n.size() == L || n[L] == '_')) {
            // "tractor_haul_3" is the row tractor_haul; "tractor_3" must not be the row "tractor"'s neighbour
            bool digits = n.size() == L;
            if (!digits) { digits = true; for (size_t i = L + 1; i < n.size(); i++) if (n[i] < '0' || n[i] > '9') digits = false; }
            if (digits) return r.k;
        }
    }
    return 0;
}
// "hooklift_d379_tipper": a box of a row's machine (not a row itself) that rides on it
bool RiderName(const std::string& n) {
    for (auto& r : g_rows) {
        size_t L = r.row.size();
        if (n.size() > L + 1 && !n.compare(0, L, r.row) && n[L] == '_' && !RowK(n)) return true;
    }
    return false;
}
uintptr_t PhysOf(uintptr_t s) {
    uintptr_t P = At<uintptr_t>(s + 0x48C0 + 0x28); if (!P) return 0;
    return At<uintptr_t>(P + 0x38);
}
uintptr_t BodyIn(uintptr_t phys, uint32_t id) {
    uintptr_t bm = At<uintptr_t>(phys + 0xD8); if (!bm) return 0;
    std::uint64_t n = At<std::uint64_t>(bm); uintptr_t arr = At<uintptr_t>(bm + 0x10);
    uint32_t i = id & 0x7FFFFF;
    if (!arr || i >= n) return 0;
    uintptr_t b = At<uintptr_t>(arr + (uintptr_t)i * 8);
    if (!b || (b & 1) || At<uint32_t>(b + 0x80) != id) return 0;
    return b;
}
bool Dynamic(uintptr_t b) { return b && At<std::uint8_t>(b + 0x88) == 2 && At<uintptr_t>(b + 0x58); }
float MassOf(uintptr_t b) { float im = At<float>(At<uintptr_t>(b + 0x58) + 0x58); return im > 0 && std::isfinite(im) ? 1.0f / im : 0; }
// ---- a bed's mass with its load. The game's loose material pushes on the bed body with its whole weight, but the bed
// body itself is light (a 2.6 t tub under 40-80 t of material), so each step the joints to the frame have to stop a
// huge push on a light body and never quite do: the frame sags and creeps over. So the bed body is given the
// load's mass (MotionProperties: inverse inertia diagonal +0x20, inverse mass +0x58, gravity factor +0x6C) with its
// gravity scaled down by as much, so it weighs what it did; put back as the bed empties.
struct Orig { uint32_t id; uintptr_t b; float im, gf, diag[3]; bool seen; };
std::vector<Orig> g_orig;
Orig* OrigOf(uint32_t id, uintptr_t b) {
    for (auto& o : g_orig) if (o.id == id && o.b == b) return &o;
    return nullptr;
}
// the body's own mass, as the game made it
float MassOrig(uint32_t id, uintptr_t b) {
    if (!b) return 0;
    Orig* o = OrigOf(id, b);
    return o ? 1.0f / o->im : MassOf(b);
}
void SetLoadMass(uintptr_t phys, uint32_t id, float extra) {
    uintptr_t b = BodyIn(phys, id);
    if (!Dynamic(b)) return;
    float* mp = (float*)At<uintptr_t>(b + 0x58);
    Orig* o = OrigOf(id, b);
    if (!o) {
        if (extra <= 1) return;
        Orig n{ id, b, mp[22], mp[27], { mp[8], mp[9], mp[10] }, true };
        if (!(n.im > 0 && n.im < 1) || !(n.gf > 0.01f && n.gf < 10) || !(n.diag[0] >= 0 && n.diag[1] >= 0 && n.diag[2] >= 0)) return;
        g_orig.push_back(n);
        o = &g_orig.back();
    }
    o->seen = true;
    float m0 = 1.0f / o->im, r = m0 / (m0 + (extra > 0 ? extra : 0));
    mp[22] = o->im * r; mp[27] = o->gf * r;
    for (int k = 0; k < 3; k++) mp[8 + k] = o->diag[k] * r;
}
void RestoreUnseen(uintptr_t phys) {
    for (size_t i = 0; i < g_orig.size();) {
        Orig& o = g_orig[i];
        if (o.seen) { o.seen = false; i++; continue; }
        uintptr_t b = BodyIn(phys, o.id);
        if (b == o.b && Dynamic(b)) {
            float* mp = (float*)At<uintptr_t>(b + 0x58);
            mp[22] = o.im; mp[27] = o.gf;
            for (int k = 0; k < 3; k++) mp[8 + k] = o.diag[k];
        }
        g_orig.erase(g_orig.begin() + i);
    }
}
bool Centre(uintptr_t m, double c[3]) {
    alignas(32) double d[4] = {};
    __try { (*(PosFn**)m)[22](d, m); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) return false;
    c[0] = d[0]; c[1] = d[1]; c[2] = d[2];
    return true;
}
// the machine's frame: of the u32 fields that name a dynamic body near it, the heaviest body
bool Find(uintptr_t phys, Mine& f) {
    double c[3];
    if (!Centre(f.m, c)) return false;
    uint32_t bestOff = 0, bestId = 0; float best = 0; int seen = 0;
    f.nOff = 0;
    char list[400] = ""; size_t ll = 0;
    for (uint32_t off = 0x100; off < 0x1400; off += 4) {
        uint32_t v;
        __try { v = At<uint32_t>(f.m + off); } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
        if (v == 0xFFFFFFFFu || (v & 0x7FFFFF) == 0) continue;
        uintptr_t b = BodyIn(phys, v);
        if (!Dynamic(b)) continue;
        const double* p = (const double*)b;
        double dx = p[0] - c[0], dy = p[1] - c[1], dz = p[2] - c[2];
        if (dx * dx + dy * dy + dz * dz > 64.0) continue;
        float mass = MassOf(b);
        if (ll < sizeof list - 40) ll += snprintf(list + ll, sizeof list - ll, " +%X=%X(%.0f kg)", off, v, mass);
        seen++;
        if (mass > best) { best = mass; bestOff = off; bestId = v; }
        if (f.nOff < kMaxOwn) f.offs[f.nOff++] = off;
    }
    if (!bestId) { Log("anti_tip: %s: no body found (%d near)", f.name.c_str(), seen); return false; }
    f.off = bestOff; f.id = bestId; f.mass = best;
    Log("anti_tip: %s: frame body %08X at +0x%X, %.0f kg; bodies near:%s", f.name.c_str(), bestId, bestOff, best, list);
    return true;
}
void Axes(const float* q, float x[3], float y[3], float z[3]) {
    float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    x[0] = 1 - 2 * (qy * qy + qz * qz); x[1] = 2 * (qx * qy + qw * qz); x[2] = 2 * (qx * qz - qw * qy);
    y[0] = 2 * (qx * qy - qw * qz); y[1] = 1 - 2 * (qx * qx + qz * qz); y[2] = 2 * (qy * qz + qw * qx);
    z[0] = 2 * (qx * qz + qw * qy); z[1] = 2 * (qy * qz - qw * qx); z[2] = 1 - 2 * (qx * qx + qy * qy);
}
// ---- the load in its bed: the game's loose material is its own simulation, not part of the bodies' mass, so a
// full bed weighs on the bodies through contact only. 0x278BF0(container + 0x108, material) = m3 of that material
// aboard; the material's bulk density (kg/m3) is a float in its entry ([S+0x3090], 0x170 each; found by value).
constexpr uint32_t RVA_VOLMAT = 0x278BF0;
using VolMatFn = double (*)(uintptr_t c, int mat);
int g_densOff = -1;
bool BedOf(uintptr_t m, int& ci, float& fl, float& tp, uint32_t& wake);
int MaterialIx(uintptr_t s, const char* nm);
void FindDensity(uintptr_t s) {
    if (g_densOff >= 0) return;
    uintptr_t b0 = At<uintptr_t>(s + 0x3090);
    int a = MaterialIx(s, "sand"), b = MaterialIx(s, "gravel"), c = MaterialIx(s, "snow");
    if (!b0 || a < 0 || b < 0 || c < 0) return;
    for (int off = 0x20; off < 0x170; off += 4)
        if (At<float>(b0 + a * 0x170 + off) == 1600.0f && At<float>(b0 + b * 0x170 + off) == 1800.0f &&
            At<float>(b0 + c * 0x170 + off) == 200.0f) { g_densOff = off; Log("anti_tip: bulk density at material +0x%X", off); return; }
    g_densOff = 0x7FFF;      // not found: loads count as 1800 kg/m3
}
// a hook truck's own load is none: the box it carries is its own machine (a rider, counted on its own body)
constexpr uint32_t VT_HOOKLIFT_ = 0x1D802C0;
float LoadOf(uintptr_t s, uintptr_t m) {
    int ci = -1; float fl = 0, tp = 0; uint32_t wake = 0;
    if (At<uintptr_t>(m) - (uintptr_t)g_ib == VT_HOOKLIFT_) return 0;
    if (!BedOf(m, ci, fl, tp, wake) || ci < 0) return 0;
    std::uint64_t nc = (At<uintptr_t>(s + 0x15DE8) - At<uintptr_t>(s + 0x15DE0)) / 0x360;
    if ((std::uint64_t)ci >= nc) return 0;
    uintptr_t c = At<uintptr_t>(s + 0x15DE0) + (uintptr_t)ci * 0x360 + 0x108;
    uintptr_t b0 = At<uintptr_t>(s + 0x3090), e0 = At<uintptr_t>(s + 0x3098);
    int nm = b0 && e0 > b0 ? (int)((e0 - b0) / 0x170) : 0; if (nm > 32) nm = 32;
    FindDensity(s);
    double kg = 0;
    for (int i = 0; i < nm; i++) {
        double v = ((VolMatFn)(g_ib + RVA_VOLMAT))(c, i);
        if (!(v > 0.001)) continue;
        float d = g_densOff < 0x170 ? At<float>(b0 + (uintptr_t)i * 0x170 + g_densOff) : 1800.0f;
        if (!(d > 0 && d < 20000)) d = 1800;
        kg += v * d;
    }
    return std::isfinite(kg) ? (float)kg : 0;
}
float LoadSafe(uintptr_t s, uintptr_t m) { __try { return LoadOf(s, m); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
// how the ground leans across the machine (rad, + = its right side higher): heights 1.0 m either side of the body,
// at its middle and 3.5 m ahead and behind
float GroundRoll(uintptr_t s, uintptr_t b) {
    const double* p = (const double*)b;
    float x[3], y[3], z[3]; Axes((const float*)(b + 0x20), x, y, z);
    float rh = sqrtf(x[0] * x[0] + x[2] * x[2]), fh = sqrtf(z[0] * z[0] + z[2] * z[2]);
    if (rh < 0.2f || fh < 0.2f) return 0;
    float rx = x[0] / rh, rz = x[2] / rh, fx = z[0] / fh, fz = z[2] / fh;
    const float W = 1.0f, L = 3.5f;
    float l = 0, r = 0;
    for (float d : { -L, 0.0f, L }) {
        float cx = (float)p[0] + fx * d, cz = (float)p[2] + fz * d;
        l += Ground(s, cx - rx * W, cz - rz * W);
        r += Ground(s, cx + rx * W, cz + rz * W);
    }
    float g = atan2f((r - l) / 3.0f, 2 * W);
    return std::isfinite(g) ? g : 0;
}
// ---- test helpers (kit_cmd "antitip fill / aboard / where"): the game's own bed fill, as its site files' fill_m3
// and its hook-truck box fill 0x118F470 do it: 0x19D0C00(container + 0x108, material, m3, h, &grid, site) lays
// grains in a container (site containers [S+0x15DE0], 0x360 each; tipper box [+0x1394], trailer [+0x1260]),
// h = top - (floor + (top - floor + 1) / 2) of the bed; 0x278A10(container + 0x108) = the m3 aboard. Materials:
// [S+0x3090], 0x170 each, name std::string first; the site's tonnage ledger double [S+0x1D0D8][material].
constexpr uint32_t RVA_LAY = 0x19D0C00, RVA_ABOARD = 0x278A10, RVA_G1 = 0x4DB7C0, RVA_G2 = 0x4DB830, RVA_G3 = 0x4DB8B0,
                   RVA_WAKE = 0x300730, VT_TIPPER = 0x1D80080, VT_HOOKLIFT = 0x1D802C0, VT_TRAILER = 0x1D7F970;
using LayFn = double (*)(uintptr_t c, int mat, double m3, float h, const void* grid, uintptr_t site);
using AboardFn = double (*)(uintptr_t c);
using GridFn = int (*)(uintptr_t g);
using WakeFn = void (*)(uintptr_t bi, uint32_t id, int how);
#pragma pack(push, 1)
struct Grid { int a, b, c; float f0, f1; std::uint64_t q; };
#pragma pack(pop)
uintptr_t MachByName(uintptr_t s, const char* nm) {
    uintptr_t b0 = At<uintptr_t>(s + 0x14EE0), e0 = At<uintptr_t>(s + 0x14EE8);
    for (uintptr_t a = b0; a < e0; a += 8) { uintptr_t m = At<uintptr_t>(a); std::string n; if (m && NameOf(m, n) && n == nm) return m; }
    return 0;
}
int MaterialIx(uintptr_t s, const char* nm) {
    uintptr_t b0 = At<uintptr_t>(s + 0x3090), e0 = At<uintptr_t>(s + 0x3098);
    int i = 0;
    for (uintptr_t a = b0; a < e0; a += 0x170, i++) { GStr g = At<GStr>(a); if (g.p && g.n == strlen(nm) && !memcmp(g.p, nm, g.n)) return i; }
    return -1;
}
// the bed of a tipper box, a hook truck's box or a trailer: its container, floor and top (trailer: given)
bool BedOf(uintptr_t m, int& ci, float& fl, float& tp, uint32_t& wake) {
    uintptr_t vt = At<uintptr_t>(m) - (uintptr_t)g_ib;
    if (vt == VT_HOOKLIFT && At<uintptr_t>(m + 0xF80)) return BedOf(At<uintptr_t>(m + 0xF80), ci, fl, tp, wake);
    if (vt == VT_TIPPER) { ci = At<int>(m + 0x1394); fl = At<float>(m + 0x1148); tp = At<float>(m + 0x114C); wake = 0; return true; }
    if (vt == VT_TRAILER) { ci = At<int>(m + 0x1260); wake = At<uint32_t>(m + 0x1104); return true; }
    return false;
}
void Fill(uintptr_t s, const char* name, const char* mat, float m3, float fl, float tp) {
    uintptr_t m = MachByName(s, name);
    if (!m) { Log("anti_tip: fill: no machine %s", name); return; }
    int mi = MaterialIx(s, mat);
    if (mi < 0) { Log("anti_tip: fill: no material %s", mat); return; }
    int ci = -1; uint32_t wake = 0;
    if (!BedOf(m, ci, fl, tp, wake)) { Log("anti_tip: fill: %s has no bed this knows", name); return; }
    std::uint64_t nc = (At<uintptr_t>(s + 0x15DE8) - At<uintptr_t>(s + 0x15DE0)) / 0x360;
    if (ci < 0 || (std::uint64_t)ci >= nc) { Log("anti_tip: fill: %s's container %d of %llu", name, ci, (unsigned long long)nc); return; }
    uintptr_t c = At<uintptr_t>(s + 0x15DE0) + (uintptr_t)ci * 0x360 + 0x108;
    float h = tp - (fl + (tp - fl + 1.0f) * 0.5f);
    Grid g{};
    g.a = ((GridFn)(g_ib + RVA_G1))(s + 0x3090); g.b = ((GridFn)(g_ib + RVA_G2))(s + 0x3090); g.c = ((GridFn)(g_ib + RVA_G3))(s + 0x3090);
    g.f0 = At<float>(s + 0x30C0); g.f1 = At<float>(s + 0x3130); g.q = At<std::uint64_t>(s + 0x3134);
    double laid = ((LayFn)(g_ib + RVA_LAY))(c, mi, (double)m3, h, &g, s);
    if (laid > 0) {
        double* ledger = At<double*>(s + 0x1D0D8);
        if (ledger) ledger[mi] += laid;
        if (wake) ((WakeFn)(g_ib + RVA_WAKE))(s + 0x48C0, wake, 1);
    }
    double aboard = ((AboardFn)(g_ib + RVA_ABOARD))(c);
    Log("anti_tip: fill %s (container %d, floor %.2f top %.2f, h %.2f): %.2f m3 of %s laid, %.2f m3 aboard", name, ci, fl, tp, h, laid, mat, aboard);
}
void Where(uintptr_t s, const char* name) {
    uintptr_t m = MachByName(s, name);
    if (!m) { Log("anti_tip: where: no machine %s", name); return; }
    double aboard = -1; int ci = -1; float fl = 0, tp = 0; uint32_t wake = 0;
    if (BedOf(m, ci, fl, tp, wake) && ci >= 0) aboard = ((AboardFn)(g_ib + RVA_ABOARD))(At<uintptr_t>(s + 0x15DE0) + (uintptr_t)ci * 0x360 + 0x108);
    for (auto& f : g_mine) if (f.m == m) {
        uintptr_t b = BodyIn(PhysOf(s), f.id);
        if (!Dynamic(b)) break;
        float x[3], y[3], z[3]; Axes((const float*)(b + 0x20), x, y, z);
        const double* p = (const double*)b;
        Log("anti_tip: where %s: at (%.2f, %.2f, %.2f), lean %.1f deg, pitch %.1f deg, up %.2f, %.2f m3 aboard", name, p[0], p[1], p[2],
            atan2f(x[1], y[1]) * 57.29578f, asinf(z[1] < -1 ? -1 : z[1] > 1 ? 1 : z[1]) * 57.29578f, y[1], aboard);
        AcquireSRWLockShared(&g_lock);
        for (auto& l : g_live) if (l.id == f.id)
            for (int i = 0; i < l.n; i++) {
                uintptr_t gb = BodyIn(PhysOf(s), l.ids[i]);
                if (!gb) continue;
                const float* gw = (const float*)(At<uintptr_t>(gb + 0x58) + 0x10);
                const float* mp = (const float*)At<uintptr_t>(gb + 0x58);
                Log("anti_tip:   body %08X %.0f kg (own %.0f), gravity x%.3f, inertia %.2g %.2g %.2g, roll rate %.2f%s", l.ids[i], MassOf(gb),
                    MassOrig(l.ids[i], gb), mp[27], mp[8], mp[9], mp[10], gw[0] * z[0] + gw[1] * z[1] + gw[2] * z[2],
                    l.ids[i] == l.bed[0] || l.ids[i] == l.bed[1] ? " (bed)" : "");
            }
        ReleaseSRWLockShared(&g_lock);
        return;
    }
    Log("anti_tip: where %s: not a machine with roll help, %.2f m3 aboard", name, aboard);
}
void TickImpl(uintptr_t s) {
    uintptr_t phys = PhysOf(s);
    uintptr_t b0 = At<uintptr_t>(s + 0x14EE0), e0 = At<uintptr_t>(s + 0x14EE8);
    std::vector<Mine> mine;
    std::vector<Live> live;
    if (phys && b0 && e0 >= b0 && (e0 - b0) / 8 < 4096) {
        for (uintptr_t a = b0; a < e0; a += 8) {
            uintptr_t m = At<uintptr_t>(a);
            std::string n;
            if (!m || !NameOf(m, n)) continue;
            float k = RowK(n);
            bool rider = k <= 0 && RiderName(n);
            if (k <= 0 && !rider) continue;
            Mine f; f.m = m; f.name = n; f.k = k; f.rider = rider;
            for (auto& o : g_mine) if (o.m == m && o.name == n) { f = o; f.k = k; break; }
            uintptr_t b = 0;
            if (f.id && At<uint32_t>(m + f.off) == f.id) b = BodyIn(phys, f.id);
            if (!Dynamic(b)) { f.id = 0; if (Find(phys, f)) b = BodyIn(phys, f.id); }
            if (!Dynamic(b)) continue;
            mine.push_back(f);
        }
        for (auto& f : mine) {
            if (f.rider) continue;
            uintptr_t b = BodyIn(phys, f.id);
            Live l{}; l.id = f.id; l.k = f.k; l.ground = GroundRoll(s, b);
            snprintf(l.name, sizeof l.name, "%s", f.name.c_str());
            for (int i = 0; i < f.nOff && l.n < kMaxGroup; i++) {
                uint32_t id = At<uint32_t>(f.m + f.offs[i]);
                bool other = false;     // a hitched machine's frame is its own, never part of this group
                for (auto& o : mine) if (!o.rider && o.m != f.m && o.id == id) other = true;
                if (!other && Dynamic(BodyIn(phys, id))) l.ids[l.n++] = id;
            }
            // a box it carries (the dump truck's body): sitting on it, lined up with it, the box's bodies roll with it
            float x[3], y[3], z[3]; Axes((const float*)(b + 0x20), x, y, z);
            const double* pb = (const double*)b;
            for (auto& r : mine) {
                if (!r.rider) continue;
                uintptr_t rb = BodyIn(phys, r.id);
                if (!Dynamic(rb)) continue;
                const double* pr = (const double*)rb;
                float d[3] = { (float)(pr[0] - pb[0]), (float)(pr[1] - pb[1]), (float)(pr[2] - pb[2]) };
                float rx[3], ry[3], rz[3]; Axes((const float*)(rb + 0x20), rx, ry, rz);
                float side = d[0] * x[0] + d[1] * x[1] + d[2] * x[2], up = d[0] * y[0] + d[1] * y[1] + d[2] * y[2],
                      fwd = d[0] * z[0] + d[1] * z[1] + d[2] * z[2];
                float lined = fabsf(rx[0] * x[0] + rx[1] * x[1] + rx[2] * x[2]);
                if (fabsf(side) > 0.6f || up < -0.3f || up > 4 || fabsf(fwd) > 5 || lined < 0.95f) continue;
                for (int i = 0; i < r.nOff && l.n < kMaxGroup; i++) {
                    uint32_t id = At<uint32_t>(r.m + r.offs[i]);
                    if (Dynamic(BodyIn(phys, id))) l.ids[l.n++] = id;
                }
            }
            if (l.n == 0) l.ids[l.n++] = f.id;
            for (int i = 0; i < l.n; i++) l.mass += MassOrig(l.ids[i], BodyIn(phys, l.ids[i]));
            // its bed: of its own bodies other than the frame, the heaviest (a trailer's tub)
            float bm = 0;
            for (int i = 0; i < f.nOff; i++) {
                uint32_t id = At<uint32_t>(f.m + f.offs[i]);
                if (id == f.id) continue;
                float m = MassOrig(id, BodyIn(phys, id));
                if (m > bm) { bm = m; l.bed[0] = id; }
            }
            l.bedLoad[0] = LoadSafe(s, f.m);
            if (!(l.bedLoad[0] > 0)) l.bedLoad[0] = 0;
            l.load = l.bedLoad[0];
            if (!l.bed[0] && l.load > 0) l.bed[0] = f.id;     // no separate tub: the frame carries it
            for (auto& r : mine) {
                if (!r.rider) continue;
                bool in = false;
                for (int i = 0; i < l.n; i++) if (l.ids[i] == r.id) in = true;
                if (in && !l.bed[1]) { l.bed[1] = r.id; l.bedLoad[1] = LoadSafe(s, r.m); l.load += l.bedLoad[1]; }
            }
            live.push_back(l);
        }
    }
    g_mine.swap(mine);
    AcquireSRWLockExclusive(&g_lock);
    g_phys = phys;
    for (auto& l : live) {
        for (auto& o : g_live) if (o.id == l.id) { l.kick = o.kick; l.logAt = o.logAt; l.trace = o.trace; }
        if (g_kick != 0 && !strcmp(l.name, g_kickName)) { l.kick = g_kick; g_kick = 0; }
    }
    g_live.swap(live);
    ReleaseSRWLockExclusive(&g_lock);
}
// turn the whole group by dw (rad/s) about the axis a through its centre of mass, as one rigid piece: a hinged bed
// or a carried box turns with the frame, so the hinge has nothing to fight
void Spin(uintptr_t phys, const Live& l, const float a[3], float dw) {
    uintptr_t bs[kMaxGroup]; float ms[kMaxGroup]; int n = 0;
    double c[3] = {}, M = 0;
    for (int i = 0; i < l.n; i++) {
        uintptr_t b = BodyIn(phys, l.ids[i]);
        if (!Dynamic(b) || At<uint32_t>(At<uintptr_t>(b + 0x58) + 0x70) == 0xFFFFFFFFu) continue;
        float m = MassOf(b); if (m <= 0) continue;
        const double* p = (const double*)b;
        for (int k = 0; k < 3; k++) c[k] += p[k] * m;
        M += m; bs[n] = b; ms[n] = m; n++;
    }
    if (n == 0 || M <= 0) return;
    for (int k = 0; k < 3; k++) c[k] /= M;
    for (int i = 0; i < n; i++) {
        uintptr_t mp = At<uintptr_t>(bs[i] + 0x58);
        float* v = (float*)mp; float* w = (float*)(mp + 0x10);
        const double* p = (const double*)bs[i];
        float r[3] = { (float)(p[0] - c[0]), (float)(p[1] - c[1]), (float)(p[2] - c[2]) };
        for (int k = 0; k < 3; k++) w[k] += dw * a[k];
        v[0] += dw * (a[1] * r[2] - a[2] * r[1]);
        v[1] += dw * (a[2] * r[0] - a[0] * r[2]);
        v[2] += dw * (a[0] * r[1] - a[1] * r[0]);
    }
}
void StepOne(uintptr_t phys, Live& l, float dt) {
    uintptr_t b = BodyIn(phys, l.id);
    if (!Dynamic(b)) return;
    uintptr_t mp = At<uintptr_t>(b + 0x58);
    float x[3], y[3], z[3]; Axes((const float*)(b + 0x20), x, y, z);
    float* w = (float*)(mp + 0x10);
    if (!std::isfinite(w[0]) || !std::isfinite(w[1]) || !std::isfinite(w[2])) return;
    if (l.kick != 0 && At<uint32_t>(mp + 0x70) != 0xFFFFFFFFu) {   // a test: a roll as a bump would give it
        Spin(phys, l, z, l.kick);
        Log("anti_tip: %s kicked %.2f rad/s (%d bodies, %.0f kg, load %.0f kg)", l.name, l.kick, l.n, l.mass, l.load);
        l.kick = 0; l.trace = 6;
    } else if (l.trace > 0) {
        l.trace--;
        Log("anti_tip: %s after the kick: roll %.2f rad/s", l.name, w[0] * z[0] + w[1] * z[1] + w[2] * z[2]);
    }
    if (At<uint32_t>(mp + 0x70) == 0xFFFFFFFFu) return;      // asleep
    if (!g_t.on || y[1] <= 0.05f) return;                      // off, or on its side already
    const float D = 3.14159265f / 180;
    float roll = atan2f(x[1], y[1]);
    float rel = roll - l.ground, s = rel < 0 ? -1.0f : 1.0f;
    float e = fabsf(rel) - g_t.db0 * D;
    if (e <= 0) return;
    // only ever back toward level: beside a steep pile the ground under one side can lean more than the machine,
    // and turning it to match would lean it further over
    if (s * roll <= 0) return;
    float ramp = e / ((g_t.db1 - g_t.db0) * D); if (ramp > 1) ramp = 1;
    ramp = ramp * ramp * (3 - 2 * ramp);
    float lean = fabsf(roll) / D;
    float fade = lean <= g_t.fade0 ? 1 : lean >= g_t.fade1 ? 0 : (g_t.fade1 - lean) / (g_t.fade1 - g_t.fade0);
    float wf = w[0] * z[0] + w[1] * z[1] + w[2] * z[2];
    // the load in the bed is the game's loose material, not part of the bodies' mass: its weight leans on them
    // through contact, so a full bed that shifts pushes the light frame over hard. While it is rolling further
    // over, help in proportion to the whole weight (bodies + load); sitting still or coming back, the plain help
    float gain = 1;
    if (l.mass > 0 && l.load > 0) { gain = 1 + g_t.loadk * l.load / l.mass; if (gain > 12) gain = 12; }
    if (s * wf <= 0) gain = 1;
    float a = g_t.amax * l.k * ramp * fade * gain;
    if (a <= 0) return;
    if (a > 0.95f) a = 0.95f;
    if (dt > 0 && dt < 0.2f) a = 1 - powf(1 - a, dt * 60);
    float wt = -s * g_t.kp * l.k * gain * e;                   // where it should go: back toward the ground's lean
    if (s * wf <= s * wt) return;                              // already coming back at least that fast
    float nf = wf + a * (wt - wf);
    float dw = nf - wf, cap = 0.25f * gain * (dt > 0 && dt < 0.2f ? dt * 60 : 1);
    if (dw > cap) dw = cap; else if (dw < -cap) dw = -cap;
    nf = wf + dw;
    Spin(phys, l, z, dw);
    ULONGLONG now = GetTickCount64();
    if (now >= l.logAt && (g_t.log || ramp >= 1)) {
        l.logAt = now + (g_t.log ? 250 : 60000);
        Log("anti_tip: %s leans %.1f deg, ground %.1f, %.1f past it; roll %.2f -> %.2f rad/s x%.1f (%d bodies, load %.0f kg)",
            l.name, roll / D, l.ground / D, rel / D, wf, nf, gain, l.n, l.load);
    }
}
}  // namespace

void Add(const std::string& row, float strength) {
    if (strength <= 0) strength = 1;
    if (strength > 3) strength = 3;
    for (auto& r : g_rows) if (r.row == row) { r.k = strength; return; }
    g_rows.push_back({ row, strength });
}
int Count() { return (int)g_rows.size(); }
void Init(std::uint8_t* ib, LogFn log) {
    g_ib = ib; Log = log;
    Ground = (GroundFn)(ib + RVA_GROUND);
    if (!g_rows.empty()) {
        std::string rows;
        for (auto& r : g_rows) { if (!rows.empty()) rows += ", "; rows += r.row; }
        Log("kit: roll help (anti_tip) for %s", rows.c_str());
    }
}
void Tick(uintptr_t s) {
    if (g_rows.empty() || !Ground) return;
    __try { TickImpl(s); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void LoadMasses(uintptr_t phys) {
    for (auto& l : g_live)
        for (int i = 0; i < 2; i++)
            if (l.bed[i] && l.bedLoad[i] > 1) { __try { SetLoadMass(phys, l.bed[i], l.bedLoad[i] * g_t.heavyk); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    __try { RestoreUnseen(phys); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void Step(uintptr_t phys, float dt) {
    if (g_rows.empty()) return;
    AcquireSRWLockExclusive(&g_lock);
    if (phys == g_phys) {
        LoadMasses(phys);
        for (auto& l : g_live) { __try { StepOne(phys, l, dt); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    }
    ReleaseSRWLockExclusive(&g_lock);
}
void Cmd(uintptr_t s, const char* line) {
    char op[16] = "", a[32] = "", b[32] = "";
    float v[6] = {};
    int n = sscanf_s(line, "%*s %15s", op, (unsigned)sizeof op);
    if (n == 1 && !strcmp(op, "on")) g_t.on = true;
    else if (n == 1 && !strcmp(op, "off")) g_t.on = false;
    else if (n == 1 && !strcmp(op, "log")) g_t.log = !g_t.log;
    else if (n == 1 && !strcmp(op, "loadk") && sscanf_s(line, "%*s %*s %f", &v[0]) == 1) g_t.loadk = v[0] < 0 ? 0 : v[0] > 3 ? 3 : v[0];
    else if (n == 1 && !strcmp(op, "heavyk") && sscanf_s(line, "%*s %*s %f", &v[0]) == 1) g_t.heavyk = v[0] < 0 ? 0 : v[0] > 2 ? 2 : v[0];
    else if (n == 1 && !strcmp(op, "set") &&
             sscanf_s(line, "%*s %*s %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
        g_t.db0 = v[0]; g_t.db1 = v[1] > v[0] + 0.5f ? v[1] : v[0] + 0.5f; g_t.kp = v[2]; g_t.amax = v[3];
        g_t.fade0 = v[4]; g_t.fade1 = v[5] > v[4] + 1 ? v[5] : v[4] + 1;
    } else if (n == 1 && !strcmp(op, "kick") && sscanf_s(line, "%*s %*s %31s %f", a, (unsigned)sizeof a, &v[0]) == 2) {
        AcquireSRWLockExclusive(&g_lock);
        snprintf(g_kickName, sizeof g_kickName, "%s", a); g_kick = v[0];
        ReleaseSRWLockExclusive(&g_lock);
        for (auto& f : g_mine) if (f.name == a) ((WakeFn)(g_ib + RVA_WAKE))(s + 0x48C0, f.id, 1);
    } else if (n == 1 && !strcmp(op, "fill")) {
        v[1] = 1.75f; v[2] = 3.05f;
        if (sscanf_s(line, "%*s %*s %31s %31s %f %f %f", a, (unsigned)sizeof a, b, (unsigned)sizeof b, &v[0], &v[1], &v[2]) >= 3) {
            __try { Fill(s, a, b, v[0], v[1], v[2]); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("anti_tip: fill failed"); }
        }
        return;
    } else if (n == 1 && !strcmp(op, "where") && sscanf_s(line, "%*s %*s %31s", a, (unsigned)sizeof a) == 1) {
        __try { Where(s, a); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("anti_tip: where failed"); }
        return;
    }
    Log("anti_tip: %s, log %s; db %.1f-%.1f deg, kp %.2f, amax %.2f, fade %.0f-%.0f deg, load x%.2f, bed mass x%.2f", g_t.on ? "on" : "OFF",
        g_t.log ? "on" : "off", g_t.db0, g_t.db1, g_t.kp, g_t.amax, g_t.fade0, g_t.fade1, g_t.loadk, g_t.heavyk);
    AcquireSRWLockShared(&g_lock);
    for (auto& l : g_live) Log("anti_tip:   %s body %08X x%.2f, %d bodies %.0f kg, load %.0f kg, ground leans %.1f deg", l.name, l.id,
                               l.k, l.n, l.mass, l.load, l.ground * 57.29578f);
    ReleaseSRWLockShared(&g_lock);
}
}  // namespace kit::stable
