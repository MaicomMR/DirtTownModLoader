// Moving parts and our own trailers, for any mod's machines: what a model or a catalog row asks for by name.
//
// Trailers of our own. A [[catalog]] row of type "towed" with trailer = "<file>.toml" (kit.cpp) appends that file to
// machines/tractor.toml's [trailer] files, so the stock tractor spec holds one more trailer spec. The game builds
// every trailer machine in its trailer factory 0xED7E40(site, class, name, ...): it takes the FIRST spec in that list
// whose name is the class ("bale_trailer"...) and passes its index to the trailer's init 0x400790(machine, site+0x48C0,
// &spec shared_ptr, index, ...) at 0xED8868, its only caller; every later use reads [machine+0xDC0]->trailers[+0x1100].
// KitTrailerIndex, called there, swaps the index for machines named after the row (<row>, <row>_N): the spec of
// the same name whose eye is the mod file's. A mod trailer therefore behaves like its class (a lowboy is a
// bale_trailer: frame, rails, rack, jack, bogie, load_boxes) with its own shapes, wheels and mesh. Spec list:
// tractor spec +0x8E0/+0x8E8, 0x250 bytes each, name std::string at +0x20, eye float3 at +0x70. The factory keeps its
// name argument at its rsp+0x6C0 (0xED7E9D), which kit_thunks.asm reads.
//
// Drawn tandem wheels. A tractor model with parts tandem_fl/fr/rl/rr (drawn only; the physics has one rear wheel per
// side, wheel_rl/wheel_rr, between the two drawn axles) gets them drawn with the physics wheel's transform (spin,
// bounce): tandem_*l follow wheel_rl, tandem_*r wheel_rr, moved along the body's z axis by their rest distance.
// The tractor's draw 0x3D80C0 submits every draw record through 0x2AF920(machine, item, ...) at 0x3D967F; the item's
// first 0x60 bytes are the part's transform (axes float4 x3 at +0, position double x,y,z at +0x40), +0x7A its record;
// the draw's own rsp+0x150 points at the part transforms (0x60 bytes each, by part index; 0x3D95EE). Model
// [machine+0x588]: parts (0x50 bytes, name std::string first) at +0/+8, records (0x2C bytes, part index first) at
// +0x18/+0x20.
//
// The trailer draw, the trailer's soil mask, the physics step and the machine panel's rows are hooked here too and
// handed to code mods (ml_api.cpp: trailer_item, trailer_mask, physics_step, machine_panel).
#include "kit_models.h"
#include "kit_water.h"
#include "ml_api.h"
#include "kit_stable.h"
#include "mod_config.h"
#include <windows.h>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>
#include <vector>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace kit::models {
namespace {
struct Str { const char* p; std::uint64_t n; };          // the game's std::string (libstdc++): pointer, length
struct Trailer { std::string row, spec; float eye[3]; };
std::vector<Trailer> g_tr;
LogFn Log = nullptr;
int g_logs = 0;

using DrawItemFn = std::uint64_t (*)(std::uintptr_t, std::uint8_t*, std::uint64_t, std::uint64_t);
DrawItemFn DrawItem = nullptr;
constexpr std::uint32_t RVA_DRAWITEM = 0x2BB3C0;
struct Tandem { int src = -1; int body = -1; float dz = 0;     // per draw record: the wheel it copies, the body part,
                                                         // its rest distance from that wheel along body z (pivots)
               int kind = 0; float piv[3] = {}; };       // kind 3..5: a moving cab part (below), its pivot (mesh)
struct Model { std::uintptr_t recs = 0; std::size_t nrec = 0; std::vector<Tandem> t; };
std::map<std::uintptr_t, Model> g_models;
SRWLOCK g_lock = SRWLOCK_INIT;

template <class T> T At(std::uintptr_t a) { return *(const T*)a; }


bool NameStarts(std::uintptr_t m, const char* pre);
std::uint8_t* g_ib = nullptr;
using MaskFn = std::uint64_t (*)(std::uintptr_t, std::uint32_t);
MaskFn OrigMask = nullptr;
constexpr float DEG = 0.01745329252f;

bool Is(const Str* s, const char* t) { std::size_t n = strlen(t); return s->n == n && !memcmp(s->p, t, n); }

Model Build(std::uintptr_t model) {
    Model m;
    std::uintptr_t pb = At<std::uintptr_t>(model), pe = At<std::uintptr_t>(model + 8);
    m.recs = At<std::uintptr_t>(model + 0x18);
    m.nrec = (At<std::uintptr_t>(model + 0x20) - m.recs) / 0x2C;
    int np = (int)((pe - pb) / 0x50), wl = -1, wr = -1, wf = -1, body = -1;
    std::vector<int> role(np, 0);                         // 1: follows wheel_rl, 2: follows wheel_rr, 3..5: cab parts
    for (int i = 0; i < np; i++) {
        auto s = (const Str*)(pb + (std::uintptr_t)i * 0x50);
        if (Is(s, "wheel_rl")) wl = i;
        else if (Is(s, "wheel_rr")) wr = i;
        else if (Is(s, "wheel_fl")) wf = i;
        else if (Is(s, "body")) body = i;
        else if (Is(s, "tandem_fl") || Is(s, "tandem_rl")) role[i] = 1;
        else if (Is(s, "tandem_fr") || Is(s, "tandem_rr")) role[i] = 2;
        else if (Is(s, "hh_steer")) role[i] = 3;
        else if (Is(s, "hh_needle_rpm")) role[i] = 4;
        else if (Is(s, "hh_needle_speed")) role[i] = 5;
    }
    bool any = false;
    m.t.resize(m.nrec);
    for (std::size_t r = 0; r < m.nrec; r++) {
        std::uint32_t part = At<std::uint32_t>(m.recs + r * 0x2C);
        if (part >= (std::uint32_t)np || !role[part]) continue;
        // part record: pivot float x,y,z at +0x30 (mesh loader 0x77140b)
        const float* pv = (const float*)(pb + (std::uintptr_t)part * 0x50 + 0x30);
        if (role[part] <= 2 && wl >= 0 && wr >= 0 && body >= 0) {
            int src = role[part] == 1 ? wl : wr;
            float dz = pv[2] - At<float>(pb + (std::uintptr_t)src * 0x50 + 0x38);
            m.t[r] = { src, body, dz }; any = true;
        } else if (role[part] >= 3 && body >= 0 && (role[part] != 3 || wf >= 0)) {
            Tandem x; x.kind = role[part]; x.src = role[part] == 3 ? wf : body; x.body = body;
            memcpy(x.piv, pv, sizeof x.piv);
            m.t[r] = x; any = true;
        }
    }
    if (!any) m.t.clear();
    return m;
}

// Moving cab parts (mods/heavy_haul truck.py / haul_parts.py; the axes here are the ones the mesh was built with, in
// mesh coords): hh_steer turns about the column (0, cos 30, -sin 30) by 14 x the front wheel's steer (wheel_fl's x axis
// against the body's), hh_needle_rpm / hh_needle_speed turn about the gauge face's inward normal (0, -sin 25, cos 25)
// by 240 deg over 0..3000 rpm ([m+0xA7C]) and 0..80 mph (the body's movement, smoothed). Like tandem_*, the game draws
// them with the body's transform and no pivot; here they get body * (pivot + rotation).
struct Gauge { double p[3] = {}; LARGE_INTEGER at = {}; float v = 0; bool ok = false; };
std::map<std::uintptr_t, Gauge> g_gauge;
void RotPose(std::uint8_t* item, const float* B, const double* bp, const float* ax, float ang, const float* piv);
// B: the body's axes (float4 x3), bp its position, W wheel_fl's axes (steering wheel only), piv the part's pivot
void CabPose(std::uintptr_t machine, std::uint8_t* item, const float* B, const double* bp, const float* W, int kind, const float* piv) {
    float ax[3], ang = 0;
    if (kind == 3) {
        float sx = W[0] * B[0] + W[1] * B[1] + W[2] * B[2], sz = W[0] * B[8] + W[1] * B[9] + W[2] * B[10];
        float steer = std::atan2(-sz, sx);                                      // + = to the left (+x)
        if (!(std::fabs(steer) < 1.0f)) steer = 0;
        ang = 14.0f * steer;
        ax[0] = 0; ax[1] = 0.8660254f; ax[2] = -0.5f;
    } else {
        float f = 0;
        if (kind == 4) f = At<float>(machine + 0xA7C) / 3000.0f;
        else {
            Gauge& g = g_gauge[machine];
            LARGE_INTEGER now, fq; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&fq);
            double dt = g.ok ? double(now.QuadPart - g.at.QuadPart) / double(fq.QuadPart) : 0;
            if (!g.ok || dt > 0.5) { memcpy(g.p, bp, sizeof g.p); g.at = now; g.ok = true; g.v = 0; }
            else if (dt > 0.004) {
                double d0 = bp[0] - g.p[0], d1 = bp[1] - g.p[1], d2 = bp[2] - g.p[2];
                float vi = (float)(std::sqrt(d0 * d0 + d1 * d1 + d2 * d2) / dt);
                if (vi > 60) vi = g.v;                                          // a teleport, not a speed
                g.v += (vi - g.v) * (float)(dt * 4 < 1 ? dt * 4 : 1);
                memcpy(g.p, bp, sizeof g.p); g.at = now;
            }
            f = g.v * 2.23694f / 80.0f;
        }
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        if (f != f) f = 0;
        ang = f * 4.1887902f;                                                   // 240 deg
        ax[0] = 0; ax[1] = -0.42261826f; ax[2] = 0.90630779f;
    }
    RotPose(item, B, bp, ax, ang, piv);
}
// item = body * (pivot + rotation by ang about the axis ax), both in body (mesh) coords
void RotPose(std::uint8_t* item, const float* B, const double* bp, const float* ax, float ang, const float* piv) {
    // Rodrigues: R = c I + s [a]x + (1 - c) a a^T, in body (mesh) coords
    float c = std::cos(ang), s = std::sin(ang), C = 1 - c, R[3][3];
    R[0][0] = c + ax[0] * ax[0] * C;          R[0][1] = ax[0] * ax[1] * C - ax[2] * s; R[0][2] = ax[0] * ax[2] * C + ax[1] * s;
    R[1][0] = ax[1] * ax[0] * C + ax[2] * s;  R[1][1] = c + ax[1] * ax[1] * C;         R[1][2] = ax[1] * ax[2] * C - ax[0] * s;
    R[2][0] = ax[2] * ax[0] * C - ax[1] * s;  R[2][1] = ax[2] * ax[1] * C + ax[0] * s; R[2][2] = c + ax[2] * ax[2] * C;
    memcpy(item, B, 0x40);
    float* o = (float*)item;
    for (int k = 0; k < 3; k++)                                                 // part axis k = sum_j R[j][k] * body axis j
        for (int e = 0; e < 3; e++)
            o[k * 4 + e] = R[0][k] * B[e] + R[1][k] * B[4 + e] + R[2][k] * B[8 + e];
    double* ip = (double*)(item + 0x40);
    for (int e = 0; e < 3; e++)
        ip[e] = bp[e] + (double)B[e] * piv[0] + (double)B[4 + e] * piv[1] + (double)B[8 + e] * piv[2];
}
void CabPart(std::uintptr_t machine, std::uint8_t* item, const std::uint8_t* T, const Tandem& t) {
    const float* B = (const float*)(T + (std::size_t)t.body * 0x60);           // body axes: B[0..2], B[4..6], B[8..10]
    const double* bp = (const double*)(T + (std::size_t)t.body * 0x60 + 0x40);
    const float* W = (const float*)(T + (std::size_t)t.src * 0x60);            // wheel_fl's x axis (spin leaves it)
    CabPose(machine, item, B, bp, W, t.kind, t.piv);
}

// ---- Moving parts of other machines (the Long-hood dump truck, a hooklift variant): every draw item goes through the
// draw-item routine's entry (KitItemSpy), which calls PoseItem first. Parts by name:
//   hh_steer, hh_needle_rpm, hh_needle_speed: as on the tractor (CabPose), from the body's and wheel_fl's transforms
//     as they were drawn just before (the records of body and wheel_fl come first in the model);
//   hh_stage1..hh_stage9: the middle stages of a telescopic hoist between the game's posed rams ram_barrel_l (at
//     the base, +z toward the pin) and ram_rod_l (at the pin, +z toward the base). A stage is modelled like the barrel:
//     pivot at the base's rest position, along +z; drawn with the barrel's axes, slid along them by
//     (length - rest length) * k / (stages + 1). Their records come after both rams'.
//   hh_tandem_l / hh_tandem_r: a tandem drawn from one physics axle at its centre (wheel_ml/mr). wheel_ml/mr are
//     moved forward along the body's z by half the tandem's spread (half the z distance between the wheel_ml and
//     hh_tandem_l pivots), hh_tandem_* get the same wheel's axes (spin) moved back by as much. After wheel_ml/mr.
//   hh_pusher: an axle beam that rides with the lift axle (wheel_rl/rr): the body's axes at the middle of the two
//     wheels. hh_pusharm: its trailing arms, turned about the body's x at their own pivot (the hanger) to follow the
//     beam's height. Both after wheel_rl/rr; hh_pusharm needs hh_pusher (its rest pose: the pusher's pivot).
// The tractor's own draw (TractorDraw) already poses hh_* parts: thread flag g_inTractor keeps them out of here.
thread_local bool g_inTractor = false;
struct PoseModel { std::uintptr_t recs = 0; std::size_t nrec = 0; std::vector<std::int8_t> role; std::vector<std::array<float, 3>> piv;
                   float lrest = 0; int nstage = 0; bool any = false; float tdz = 0; float push[3] = {}; };
std::map<std::uintptr_t, PoseModel> g_poseModels;       // by model
struct Xf { float a[16] = {}; double p[3] = {}; };
struct PoseState { float B[16] = {}, W[16] = {}, RB[16] = {}; double bp[3] = {}, rbp[3] = {}, rp[3] = {}; Xf ml, mr; double rl[3] = {}, rr[3] = {}; };
std::map<std::uintptr_t, PoseState> g_poseState;        // by machine
SRWLOCK g_poseLock = SRWLOCK_INIT;
enum { PR_BODY = 1, PR_WFL, PR_BARREL, PR_ROD, PR_STEER, PR_RPM, PR_SPEED, PR_WML, PR_WMR, PR_TANL, PR_TANR, PR_WRL, PR_WRR,
       PR_PUSHER, PR_PUSHARM, PR_STAGE = 32 };

PoseModel BuildPose(std::uintptr_t model) {
    PoseModel m;
    std::uintptr_t pb = At<std::uintptr_t>(model), pe = At<std::uintptr_t>(model + 8);
    m.recs = At<std::uintptr_t>(model + 0x18);
    m.nrec = (At<std::uintptr_t>(model + 0x20) - m.recs) / 0x2C;
    int np = (int)((pe - pb) / 0x50);
    if (np <= 0 || np > 512 || m.nrec > 4096) return m;
    std::vector<std::int8_t> prole(np, 0);
    int barrel = -1, rod = -1, wf = -1, body = -1, cab = 0, wml = -1, wmr = -1, tl = -1, tr = -1, wrl = -1, wrr = -1, pu = -1, pa = -1;
    for (int i = 0; i < np; i++) {
        auto s = (const Str*)(pb + (std::uintptr_t)i * 0x50);
        if (Is(s, "body")) { prole[i] = PR_BODY; body = i; }
        else if (Is(s, "wheel_fl")) { prole[i] = PR_WFL; wf = i; }
        else if (Is(s, "wheel_ml")) wml = i;
        else if (Is(s, "wheel_mr")) wmr = i;
        else if (Is(s, "wheel_rl")) wrl = i;
        else if (Is(s, "wheel_rr")) wrr = i;
        else if (Is(s, "hh_tandem_l")) tl = i;
        else if (Is(s, "hh_tandem_r")) tr = i;
        else if (Is(s, "hh_pusher")) pu = i;
        else if (Is(s, "hh_pusharm")) pa = i;
        else if (Is(s, "ram_barrel_l")) { prole[i] = PR_BARREL; barrel = i; }
        else if (Is(s, "ram_rod_l")) { prole[i] = PR_ROD; rod = i; }
        else if (Is(s, "hh_steer")) { prole[i] = PR_STEER; cab++; }
        else if (Is(s, "hh_needle_rpm")) { prole[i] = PR_RPM; cab++; }
        else if (Is(s, "hh_needle_speed")) { prole[i] = PR_SPEED; cab++; }
        else if (s->n == 9 && !memcmp(s->p, "hh_stage", 8) && s->p[8] >= '1' && s->p[8] <= '9') {
            prole[i] = (std::int8_t)(PR_STAGE + (s->p[8] - '0')); m.nstage = std::max(m.nstage, s->p[8] - '0');
        }
    }
    auto pz = [&](int i) { return ((const float*)(pb + (std::uintptr_t)i * 0x50 + 0x30))[2]; };
    if (wml >= 0 && wmr >= 0 && tl >= 0 && tr >= 0) {
        m.tdz = (pz(wml) - pz(tl)) * 0.5f;
        prole[wml] = PR_WML; prole[wmr] = PR_WMR; prole[tl] = PR_TANL; prole[tr] = PR_TANR; cab++;
    }
    if (wrl >= 0 && wrr >= 0 && pu >= 0) {
        memcpy(m.push, (const float*)(pb + (std::uintptr_t)pu * 0x50 + 0x30), 12);
        prole[wrl] = PR_WRL; prole[wrr] = PR_WRR; prole[pu] = PR_PUSHER; cab++;
        if (pa >= 0) prole[pa] = PR_PUSHARM;
    }
    if (body < 0 || (!cab && !m.nstage)) return m;     // nothing of ours in this model
    if (m.nstage && (barrel < 0 || rod < 0)) m.nstage = 0;
    if (m.nstage) {
        const float* a = (const float*)(pb + (std::uintptr_t)barrel * 0x50 + 0x30);
        const float* b = (const float*)(pb + (std::uintptr_t)rod * 0x50 + 0x30);
        m.lrest = std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    }
    m.role.assign(m.nrec, 0); m.piv.assign(m.nrec, {});
    for (std::size_t r = 0; r < m.nrec; r++) {
        std::uint32_t part = At<std::uint32_t>(m.recs + r * 0x2C);
        if (part >= (std::uint32_t)np) continue;
        std::int8_t ro = prole[part];
        if (ro == PR_STEER && wf < 0) ro = 0;
        if (ro >= PR_STAGE && !m.nstage) ro = 0;
        m.role[r] = ro;
        memcpy(m.piv[r].data(), (const float*)(pb + (std::uintptr_t)part * 0x50 + 0x30), 12);
        if (ro >= PR_STEER) m.any = true;
    }
    return m;
}

void PoseItemImpl(std::uintptr_t obj, std::uint8_t* item) {
    std::uintptr_t model = At<std::uintptr_t>(obj + 0x588);
    if (!model) return;
    std::uintptr_t recs = At<std::uintptr_t>(model + 0x18);
    std::size_t nrec = (At<std::uintptr_t>(model + 0x20) - recs) / 0x2C;
    std::uint16_t rec = *(const std::uint16_t*)(item + 0x7A);
    int role = 0; float piv[3] = {}; float lrest = 0; int nstage = 0; float tdz = 0, push[3] = {};
    bool known = false, any = false;
    AcquireSRWLockShared(&g_poseLock);
    auto it = g_poseModels.find(model);
    if (it != g_poseModels.end() && it->second.recs == recs && it->second.nrec == nrec) {
        known = true; any = it->second.any;
        if (any && rec < it->second.role.size()) {
            role = it->second.role[rec]; memcpy(piv, it->second.piv[rec].data(), 12);
            lrest = it->second.lrest; nstage = it->second.nstage;
            tdz = it->second.tdz; memcpy(push, it->second.push, 12);
        }
    }
    ReleaseSRWLockShared(&g_poseLock);
    if (!known) {
        PoseModel m = BuildPose(model);
        if (m.any && g_logs < 40) {
            g_logs++;
            int c = 0; for (auto r : m.role) if (r >= PR_STEER) c++;
            Log("kit: model %p: %d moving part record(s) (steering wheel, needles, %d hoist stage(s), rest length %.2f m%s%s)",
                (void*)model, c, m.nstage, m.lrest, m.tdz != 0 ? ", tandem from one axle" : "", m.push[1] != 0 ? ", pusher on the lift axle" : "");
        }
        AcquireSRWLockExclusive(&g_poseLock);
        g_poseModels[model] = m;
        ReleaseSRWLockExclusive(&g_poseLock);
        return;                                           // from the next item on
    }
    if (!any || !role) return;
    AcquireSRWLockExclusive(&g_poseLock);
    PoseState& S = g_poseState[obj];
    switch (role) {
    case PR_BODY: memcpy(S.B, item, 0x40); memcpy(S.bp, item + 0x40, 24); break;
    case PR_WFL: memcpy(S.W, item, 0x40); break;
    case PR_BARREL: memcpy(S.RB, item, 0x40); memcpy(S.rbp, item + 0x40, 24); break;
    case PR_ROD: memcpy(S.rp, item + 0x40, 24); break;
    case PR_WML: memcpy(S.ml.a, item, 0x40); memcpy(S.ml.p, item + 0x40, 24); break;
    case PR_WMR: memcpy(S.mr.a, item, 0x40); memcpy(S.mr.p, item + 0x40, 24); break;
    case PR_WRL: memcpy(S.rl, item + 0x40, 24); break;
    case PR_WRR: memcpy(S.rr, item + 0x40, 24); break;
    default: break;
    }
    PoseState s = S;
    ReleaseSRWLockExclusive(&g_poseLock);
    if (role == PR_STEER || role == PR_RPM || role == PR_SPEED) {
        if (s.B[0] == 0 && s.B[1] == 0 && s.B[2] == 0) return;
        CabPose(obj, item, s.B, s.bp, s.W, role - PR_STEER + 3, piv);
    } else if (role > PR_STAGE) {
        if (s.RB[8] == 0 && s.RB[9] == 0 && s.RB[10] == 0) return;
        double d0 = s.rp[0] - s.rbp[0], d1 = s.rp[1] - s.rbp[1], d2 = s.rp[2] - s.rbp[2];
        double L = std::sqrt(d0 * d0 + d1 * d1 + d2 * d2);
        if (!(L < 50)) return;
        double off = (L - lrest) * (role - PR_STAGE) / (nstage + 1);
        memcpy(item, s.RB, 0x30);
        double* ip = (double*)(item + 0x40);
        for (int e = 0; e < 3; e++) ip[e] = s.rbp[e] + (double)s.RB[8 + e] * off;
    } else if (role >= PR_WML && role <= PR_TANR) {                      // the tandem from its one physics axle
        if (s.B[8] == 0 && s.B[9] == 0 && s.B[10] == 0) return;
        const Xf& w = (role == PR_WML || role == PR_TANL) ? s.ml : s.mr;
        if (w.p[0] == 0 && w.p[1] == 0 && w.p[2] == 0) return;
        double dz = (role <= PR_WMR) ? tdz : -tdz;
        memcpy(item, w.a, 0x40);
        double* ip = (double*)(item + 0x40);
        for (int e = 0; e < 3; e++) ip[e] = w.p[e] + (double)s.B[8 + e] * dz;
    } else if (role == PR_PUSHER || role == PR_PUSHARM) {               // the pusher's beam and arms ride with wheel_rl/rr
        if (s.B[8] == 0 && s.B[9] == 0 && s.B[10] == 0) return;
        if ((s.rl[0] == 0 && s.rl[1] == 0 && s.rl[2] == 0) || (s.rr[0] == 0 && s.rr[1] == 0 && s.rr[2] == 0)) return;
        double mid[3], x[3], len = 0;
        for (int e = 0; e < 3; e++) { mid[e] = (s.rl[e] + s.rr[e]) * 0.5; x[e] = s.rl[e] - s.rr[e]; len += x[e] * x[e]; }
        len = std::sqrt(len);
        if (!(len > 0.5 && len < 5)) return;
        if (role == PR_PUSHER) {                                          // x along the axle, y as near the body's as can be
            for (double& v : x) v /= len;
            double by = s.B[4] * x[0] + s.B[5] * x[1] + s.B[6] * x[2], y[3], yl = 0;
            for (int e = 0; e < 3; e++) { y[e] = s.B[4 + e] - by * x[e]; yl += y[e] * y[e]; }
            yl = std::sqrt(yl);
            if (!(yl > 0.5)) return;
            for (double& v : y) v /= yl;
            double z[3] = { x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0] };
            if (z[0] * s.B[8] + z[1] * s.B[9] + z[2] * s.B[10] < 0) for (double& v : z) v = -v;
            float* o = (float*)item;
            memcpy(item, s.B, 0x40);
            for (int e = 0; e < 3; e++) { o[e] = (float)x[e]; o[4 + e] = (float)y[e]; o[8 + e] = (float)z[e]; }
            double* ip = (double*)(item + 0x40);
            memcpy(ip, mid, 24);
        } else {                                                          // turn about the hanger to the beam's height
            double d[3] = { mid[0] - s.bp[0], mid[1] - s.bp[1], mid[2] - s.bp[2] };
            double ly = s.B[4] * d[0] + s.B[5] * d[1] + s.B[6] * d[2], lz = s.B[8] * d[0] + s.B[9] * d[1] + s.B[10] * d[2];
            double v0y = push[1] - piv[1], v0z = push[2] - piv[2], v1y = ly - piv[1], v1z = lz - piv[2];
            float ang = (float)std::atan2(v0y * v1z - v0z * v1y, v0y * v1y + v0z * v1z);
            if (!(std::fabs(ang) < 0.6f)) return;
            const float ax[3] = { 1, 0, 0 };
            RotPose(item, s.B, s.bp, ax, ang, piv);
        }
    }
}

void Tandems(std::uintptr_t machine, std::uint8_t* item, std::uintptr_t rsp) {
    std::uintptr_t model = At<std::uintptr_t>(machine + 0x588);
    if (!model) return;
    std::uintptr_t recs = At<std::uintptr_t>(model + 0x18);
    std::size_t nrec = (At<std::uintptr_t>(model + 0x20) - recs) / 0x2C;
    std::uint16_t rec = *(const std::uint16_t*)(item + 0x7A);
    Tandem t;
    bool known = false;
    AcquireSRWLockShared(&g_lock);
    auto it = g_models.find(model);
    if (it != g_models.end() && it->second.recs == recs && it->second.nrec == nrec) {
        known = true;
        if (rec < it->second.t.size()) t = it->second.t[rec];
    }
    ReleaseSRWLockShared(&g_lock);
    if (!known) {                                         // first sight of this model (or a new one at its address)
        Model m = Build(model);
        if (rec < m.t.size()) t = m.t[rec];
        bool any = !m.t.empty();
        float d0 = 0, d1 = 0; int moving = 0, wheels = 0;
        for (auto& x : m.t) if (x.src >= 0) {
            if (x.kind >= 3) { moving++; continue; }
            wheels++; if (!d0) d0 = x.dz; else if (x.dz != d0) d1 = x.dz;
        }
        AcquireSRWLockExclusive(&g_lock);
        g_models[model] = std::move(m);
        ReleaseSRWLockExclusive(&g_lock);
        if (any && g_logs < 40) {
            g_logs++;
            if (wheels) Log("kit: tractor model %p: drawn tandem wheels follow the rear wheels (rest offsets %.2f / %.2f m)", (void*)model, d0, d1);
            if (moving) Log("kit: tractor model %p: %d moving cab part record(s) (steering wheel, rpm and speed needles)", (void*)model, moving);
        }
    }
    if (t.src < 0) return;
    auto T = At<const std::uint8_t*>(rsp + 0x150);
    const std::uint8_t* W = T + (std::size_t)t.src * 0x60;
    const float* bz = (const float*)(T + (std::size_t)t.body * 0x60 + 0x20);
    const double* wp = (const double*)(W + 0x40);
    if (t.kind >= 3) { CabPart(machine, item, T, t); return; }
    double* ip = (double*)(item + 0x40);
    // Parts the tractor code does not know (tandem_*) get the body's transform without their pivot, so the item's
    // own position says nothing: the rest distance comes from the model's pivots (Build).
    memcpy(item, W, 0x40);
    for (int k = 0; k < 3; k++) ip[k] = wp[k] + bz[k] * (double)t.dz;
}
bool NameStarts(std::uintptr_t m, const char* pre) {
    auto n = (const Str*)(m + 8);
    std::size_t L = strlen(pre);
    return n->p && n->n >= L && n->n < 64 && !memcmp(n->p, pre, L) && (n->n == L || n->p[L] == '_');
}
// rows of mods' catalogs: machines named <row> or <row>_N
bool RowOf(std::uintptr_t m, const std::vector<std::string>& rows) {
    for (auto& r : rows) if (NameStarts(m, r.c_str())) return true;
    return false;
}
int TrailerIndex(const void* nameP, const std::uintptr_t* sp, int idx) {
    auto name = (const Str*)nameP;
    if (!name || !name->p || !sp || !sp[0]) return idx;
    for (auto& t : g_tr) {
        std::size_t L = t.row.size();
        if (name->n < L || memcmp(name->p, t.row.data(), L) || (name->n > L && name->p[L] != '_')) continue;
        std::uintptr_t s = sp[0], b = At<std::uintptr_t>(s + 0x8E0), e = At<std::uintptr_t>(s + 0x8E8);
        int n = (int)((e - b) / 0x250), hit = -1;
        for (int i = 0; i < n; i++) {
            std::uintptr_t ts = b + (std::uintptr_t)i * 0x250;
            auto nm = (const Str*)(ts + 0x20);
            auto eye = (const float*)(ts + 0x70);
            if (nm->n == t.spec.size() && !memcmp(nm->p, t.spec.data(), nm->n) && fabsf(eye[0] - t.eye[0]) < 1e-3f &&
                fabsf(eye[1] - t.eye[1]) < 1e-3f && fabsf(eye[2] - t.eye[2]) < 1e-3f)
                hit = i;
        }
        if (g_logs < 40) {
            g_logs++;
            if (hit >= 0) Log("kit: trailer %.*s uses its own spec (%s, index %d of %d; the game picked %d)", (int)name->n, name->p, t.spec.c_str(), hit, n, idx);
            else Log("kit: trailer %.*s: no %s spec with eye %.2f %.2f %.2f in the tractor's list (%d specs): built as the stock %s",
                     (int)name->n, name->p, t.spec.c_str(), t.eye[0], t.eye[1], t.eye[2], n, t.spec.c_str());
        }
        return hit >= 0 ? hit : idx;
    }
    return idx;
}

std::uint64_t TractorDraw(std::uintptr_t machine, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9, std::uintptr_t rsp) {
    __try { Tandems(machine, item, rsp); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g_inTractor = true;
    std::uint64_t r = DrawItem(machine, item, mode, r9);
    g_inTractor = false;
    return r;
}
}  // namespace

void AddTrailer(const std::string& row, const std::string& spec, const float eye[3]) {
    Trailer t{ row, spec, { eye[0], eye[1], eye[2] } };
    g_tr.push_back(t);
}
int Trailers() { return (int)g_tr.size(); }

bool TrailerInfo(const std::string& toml, std::string& name, float eye[3]) {
    std::istringstream in(toml);
    std::string line, sec;
    bool gotName = false, gotEye = false;
    auto key = [](const std::string& l, const char* k) {
        std::size_t n = strlen(k);
        if (l.compare(0, n, k)) return false;
        std::size_t p = l.find_first_not_of(" \t", n);
        return p != std::string::npos && l[p] == '=';
    };
    while (std::getline(in, line)) {
        std::size_t a = line.find_first_not_of(" \t\r");
        if (a == std::string::npos || line[a] == '#') continue;
        line = line.substr(a);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line[0] == '[') { sec = line; continue; }
        if (sec.empty() && key(line, "name")) {
            std::size_t q0 = line.find('"'), q1 = q0 == std::string::npos ? q0 : line.find('"', q0 + 1);
            if (q1 != std::string::npos) { name = line.substr(q0 + 1, q1 - q0 - 1); gotName = !name.empty(); }
        } else if (sec == "[frame]" && key(line, "eye")) {
            std::size_t b = line.find('[');
            gotEye = b != std::string::npos && sscanf_s(line.c_str() + b, "[ %f , %f , %f", &eye[0], &eye[1], &eye[2]) == 3;
        }
    }
    return gotName && gotEye;
}

int TrailerIndexGuarded(const void* name, const std::uintptr_t* sp, int idx) { return TrailerIndex(name, sp, idx); }
void PoseItem(std::uintptr_t obj, std::uint8_t* item) {
    if (g_inTractor || !obj || !item) return;
    __try { PoseItemImpl(obj, item); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
std::uint64_t TractorDrawEntry(std::uintptr_t m, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9, std::uintptr_t rsp) {
    return TractorDraw(m, item, mode, r9, rsp);
}

// ---- A machine's engine voice from another engine of the game (catalog voice = "hauler") ----
// Voice. Every machine has an engine sound record (0x1AE0 bytes, by its number in S+0x14EE0, at [audio+0x1B40]); its
// voice comes in 0xA321A0: the audio.toml engine whose name (or alias, table 0x1D52B20) is the machine's, else
// medium_loader (the stock tractor's), as a pointer at [record+0x30] to that engine's 0x140 bytes at
// audio+0xA0 + i*0x140 (+4 gain, +0xC the synth: turbo +0x98, spool_s +0x9C). The synth (0xA3B4E0(audio, record),
// on the audio thread) works the engine's number back out of that pointer for its recorded loops (audio+0x1E48 +
// i*0x60), so the pointer must stay one of the ten. A catalog row with voice = "<engine>" gets that engine's (the
// Long-hood tractor and dump truck: "hauler", index 3, a big straight-six diesel), set after that routine's call
// 0xA32351 (KitVoice); while the synth works such a machine's record (KitSynthPre / Post around its calls) the row's
// voice_turbo / voice_gain / voice_spool change that engine's turbo whistle, gain and spool time, put back right after,
// so the real engine's machines never hear them.
namespace {
struct VoiceRow { std::string row; int engine = -1; std::string engineName; float turbo = 0, gain = 0, spool = 0; };
std::vector<VoiceRow> g_voices;
constexpr int REC_MAX = 8;
struct HaulRec { std::uintptr_t rec; int row; };
HaulRec g_haulRec[REC_MAX] = {};                         // engine sound records of such machines (set on the main thread)
bool g_voiceLogged = false;
struct SynthSave { std::uintptr_t voice = 0; float gain = 0, turbo = 0, spool = 0; };
thread_local SynthSave t_save;
// the audio.toml engines by number: name pointers at 0x1D8B6C0 + i * 0x20 (ten of them)
int EngineIndex(const std::string& name) {
    for (int i = 0; i < 10; i++) {
        const char* n = At<const char*>((std::uintptr_t)g_ib + 0x1D8B6C0 + i * 0x20);
        if (n && name == n) return i;
    }
    return -1;
}
void VoiceFor(std::uintptr_t rec, std::uintptr_t audio) {
    std::uintptr_t m = At<std::uintptr_t>(rec);
    int row = -1;
    for (int i = 0; m && audio && i < (int)g_voices.size() && row < 0; i++)
        if (NameStarts(m, g_voices[i].row.c_str())) row = i;
    if (row >= 0 && g_voices[row].engine < 0) g_voices[row].engine = EngineIndex(g_voices[row].engineName);
    if (row >= 0 && g_voices[row].engine < 0) row = -1;
    int free = -1, at = -1;
    for (int i = 0; i < REC_MAX; i++) { if (g_haulRec[i].rec == rec) at = i; if (!g_haulRec[i].rec && free < 0) free = i; }
    if (row < 0) { if (at >= 0) g_haulRec[at].rec = 0; return; }
    if (at < 0) at = free;
    if (at >= 0) g_haulRec[at] = { rec, row };
    const VoiceRow& V = g_voices[row];
    std::uintptr_t v = audio + 0xA0 + (std::uintptr_t)V.engine * 0x140;
    *(std::uintptr_t*)(rec + 0x30) = v;
    if (!g_voiceLogged) {
        g_voiceLogged = true;
        Log("kit: %s engine: the %s voice (turbo %.2f, spool %.2f s, gain %.3f)", V.row.c_str(), V.engineName.c_str(),
            At<float>(v + 0x98), At<float>(v + 0x9C), At<float>(v + 4));
    }
}
int RowOfRec(std::uintptr_t rec) {
    for (int i = 0; i < REC_MAX; i++) if (g_haulRec[i].rec == rec) return g_haulRec[i].row;
    return -1;
}
}  // namespace
}  // namespace kit::models
extern "C" void KitSynthPre(std::uintptr_t rec) {
    using namespace kit::models;
    t_save.voice = 0;
    __try {
        int row = rec ? RowOfRec(rec) : -1;
        if (row < 0 || row >= (int)g_voices.size()) return;
        const VoiceRow& V = g_voices[row];
        if (!V.turbo && !V.gain && !V.spool) return;
        std::uintptr_t v = *(const std::uintptr_t*)(rec + 0x30);
        if (!v) return;
        float* f = (float*)v;
        t_save.voice = v; t_save.gain = f[1]; t_save.turbo = f[0x98 / 4]; t_save.spool = f[0x9C / 4];
        if (V.gain > 0) f[1] = t_save.gain * V.gain;                                          // louder (or softer) overall
        if (V.turbo > 0) f[0x98 / 4] = (t_save.turbo > 1.f ? t_save.turbo : 1.f) * V.turbo;   // turbo whistle and intake hiss
        if (V.spool > 0) f[0x9C / 4] = V.spool;                                               // spool time, s
    } __except (EXCEPTION_EXECUTE_HANDLER) { t_save.voice = 0; }
}
extern "C" void KitSynthPost() {
    using namespace kit::models;
    __try {
        if (!t_save.voice) return;
        float* f = (float*)t_save.voice;
        f[1] = t_save.gain; f[0x98 / 4] = t_save.turbo; f[0x9C / 4] = t_save.spool;
        t_save.voice = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
namespace kit::models {
namespace {
// ---- Dump-only hook trucks (catalog dump_only = true; the Long-hood dump truck) ----
// The hook truck's update (vtable 0x1D802C0 slot 3: 0x235490(machine, site, float dt, input)) drives one ram. With
// the lock pinned (byte [+0xF70] = 1) Down / Up tip the arm and its box about the tip pivot (tip_rate); drawn back
// (0) they swing the leg out to set the box down (swing_rate). U asks for the other state (byte [+0xF71]) and the
// update flips [+0xF70] once the arm is home. A machine spawns drawn back. The slide [+0xF6C] (0 in, -1 out) moves
// at slide_rate (spec +0x4F8), which the d379's file sets to 0. For a d379 the loader pins the lock before every
// update and drops the request, so its body only tips and stays on the hook.
// The machine panel's hook-truck rows (in the HUD lambda, rbx = its captures, [[rbx+0x1B0]] = the machine) call the
// row routine 0x12B4E50 at 0x12BFA0B (LOCK, "##arm"), 0x12BFC53 (SLIDE) and 0x12BFD54 (HOOK, "##hookbar"); those
// calls come here through a stub that keeps rbx (*g_armCap). For a d379: LOCK shows as BED, SLIDE and HOOK not at all.
using HudRowFn = void (*)(std::uintptr_t panel, const char* id, const char* label, std::uint64_t active, const char* value,
                          std::uint64_t binding, void* hints);
using HintVecFn = void* (*)(void* vec, const void* span);
using FreeFn = void (*)(void* p);
HudRowFn HudRow = nullptr; HintVecFn HintVec = nullptr; FreeFn VecFree = nullptr, StrFree = nullptr;
constexpr std::uint32_t ACT_LIFT = 0x11, ACT_TAILGATE = 0x2C;   // in the game's action table (0x1B3B348, 0x48 each)
using HlUpdateFn = void (*)(std::uintptr_t m, std::uintptr_t site, float dt, std::uintptr_t input);
HlUpdateFn g_hlUpdate = nullptr;
std::uint64_t* g_armCap = nullptr;
std::vector<std::string> g_dumpOnly, g_liftUp;          // rows: the lock pinned; the lift axle up at the start
bool IsDumpOnly(std::uintptr_t m) { return m && RowOf(m, g_dumpOnly); }
// A lift_axle_up row starts with its pusher axle (the game's lift axle, H) up: once per machine and body id ([m+0xDC0],
// the id the lift routine 0x2330E0 hands the physics) the lift flag [m+0xF72] is set; the game raises it at lift_rate.
struct Raised { std::uintptr_t m; std::uint32_t id; };
Raised g_raised[32] = {};
int g_raisedNext = 0;
void Pin(std::uintptr_t m) {
    __try {
        if (!IsDumpOnly(m)) return;
        *(std::uint8_t*)(m + 0xF70) = 1; *(std::uint8_t*)(m + 0xF71) = 0;
        if (!RowOf(m, g_liftUp)) return;
        std::uint32_t id = At<std::uint32_t>(m + 0xDC0);
        for (auto& r : g_raised) if (r.m == m && r.id == id) return;
        g_raised[g_raisedNext] = { m, id }; g_raisedNext = (g_raisedNext + 1) % 32;
        *(std::uint8_t*)(m + 0xF72) = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
std::uintptr_t ArmRowMachine() {
    __try {
        std::uintptr_t pm = g_armCap && *g_armCap ? At<std::uintptr_t>(*g_armCap + 0x1B0) : 0;
        std::uintptr_t m = pm ? At<std::uintptr_t>(pm) : 0;
        return IsDumpOnly(m) ? m : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}  // namespace

void HookliftUpdate(std::uintptr_t m, std::uintptr_t site, float dt, std::uintptr_t input) {
    Pin(m);
    g_hlUpdate(m, site, dt, input);
}
void SetHookliftUpdate(void* orig) { g_hlUpdate = (HlUpdateFn)orig; }
void SetArmRows(std::uint64_t* capSlot) { g_armCap = capSlot; }
void ArmRow(std::uintptr_t panel, const char* id, const char* label, std::uint64_t active, const char* value,
            std::uint64_t binding, void* hints) {
    std::uintptr_t m = ArmRowMachine();
    if (!m || !id) { HudRow(panel, id, label, active, value, binding, hints); return; }
    if (!strcmp(id, "##slide") || !strcmp(id, "##hookbar")) return;
    if (strcmp(id, "##arm") || !hints) { HudRow(panel, id, label, active, value, binding, hints); return; }
    float deg = At<float>(m + 0xF64) / DEG;
    static char bed[32];
    if (deg < 1) snprintf(bed, sizeof bed, "down");
    else snprintf(bed, sizeof bed, "%.0f deg", deg);
    // the game's hints: Down "out" and Up "home" as raise / lower, U's lock hints left out; each hint 0x28 bytes: the key's
    // text as the game's string {p, n, sso[16]} and the hint's text at +0x20 (copied: HintVec copies the strings)
    struct Vec { std::uint8_t* b; std::uint8_t* e; std::uint8_t* c; };
    const Vec* v = (const Vec*)hints;
    alignas(16) std::uint8_t h[4][0x28];
    std::uint64_t n = 0;
    for (std::uint8_t* p = v->b; p && p + 0x28 <= v->e && n < 4; p += 0x28) {
        const char* t = *(const char**)(p + 0x20);
        const char* to = !t ? nullptr : !strcmp(t, "out") ? "raise" : !strcmp(t, "home") ? "lower" : nullptr;
        if (!to) continue;                                // U's lock hints ("lock", "home to lock", ...)
        memcpy(h[n], p, 0x28);
        *(const char**)(h[n] + 0x20) = to;
        n++;
    }
    struct { void* p; std::uint64_t n; } span{ h, n };
    alignas(16) std::uint8_t vec[0x20] = {};
    HintVec(vec, &span);
    HudRow(panel, id, "BED", deg >= 1 ? 1 : 0, bed, binding, vec);
    VecFree(vec);
}

// ---- Tailgate lock for hook trucks ----
// The game's Tailgate lock (action 0x2C, machines.tailgate_lock) comes with no key, so a hook truck's body could not be
// let go. Its routine 0xCADEF0(site) does the whole job: the driven machine as a hook truck (0xC7D1D0), the body it
// carries [m+0xF80] with a tailgate (byte [box+0x1140]) and yours, then flips the latch byte [box+0x138C] (1 locked)
// and logs "tipper: <box>'s tailgate ..." itself. The loader's key calls it, one frame after the press, and only when
// the latch has not changed in between (a player who bound the game's own action to the same key gets one flip).
namespace {
using TailgateFn = void (*)(std::uintptr_t site);
constexpr std::uint32_t RVA_TAILGATE = 0xCADEF0, VT_HOOKLIFT = 0x1D802C0;
int g_tgOk = -1;                                      // -1 not checked, 0 the routine is not what was expected, 1 ok
std::uintptr_t g_tgBox = 0; int g_tgLatch = -1;       // a press waiting for the next frame
bool g_tgWas = false;
std::uintptr_t DrivenHookBody(std::uintptr_t s) {
    if (At<std::int32_t>(s + 0x152F0) != 2) return 0;
    std::int32_t i = At<std::int32_t>(s + 0x152EC);
    std::uintptr_t b = At<std::uintptr_t>(s + 0x14EE0), e = At<std::uintptr_t>(s + 0x14EE8);
    if (i < 0 || (std::uint64_t)i >= (e - b) / 8) return 0;
    std::uintptr_t m = At<std::uintptr_t>(b + (std::uint64_t)i * 8);
    if (!m || At<std::uintptr_t>(m) != (std::uintptr_t)(g_ib + VT_HOOKLIFT)) return 0;
    std::uintptr_t box = At<std::uintptr_t>(m + 0xF80);
    return box && At<std::uint8_t>(box + 0x1140) ? box : 0;
}
void TailgateKeyImpl(std::uintptr_t s) {
    if (g_tgOk < 0) {
        g_tgOk = !memcmp(g_ib + RVA_TAILGATE, "\x53\x48\x83\xEC\x20\x48\x89\xCB\x83\xB9\xF0\x52\x01\x00\x02", 15) &&
                 !memcmp(g_ib + RVA_TAILGATE + 0x98, "\x80\xB0\x8C\x13\x00\x00\x01", 7) ? 1 : 0;   // xor [rax+0x138C], 1
        // (not the vtable's update slot: dump_only rows put the loader's HookliftUpdate there)
        if (!g_tgOk) Log("kit: the game's tailgate lock is not what was expected: the tailgate lock key is off");
    }
    if (!g_tgOk) return;
    if (g_tgBox) {                                    // pressed last frame
        std::uintptr_t box = DrivenHookBody(s);
        if (box == g_tgBox && At<std::uint8_t>(box + 0x138C) == g_tgLatch) ((TailgateFn)(g_ib + RVA_TAILGATE))(s);
        g_tgBox = 0;
    }
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    bool down = pid == GetCurrentProcessId() && cfg::Held(cfg::Key("mod_loader", "tailgate lock"));
    if (down && !g_tgWas) {
        if (std::uintptr_t box = DrivenHookBody(s)) { g_tgBox = box; g_tgLatch = At<std::uint8_t>(box + 0x138C); }
    }
    g_tgWas = down;
}
}  // namespace
void TailgateKey(std::uintptr_t site) {
    if (!site || !g_ib) return;
    __try { TailgateKeyImpl(site); } __except (EXCEPTION_EXECUTE_HANDLER) { g_tgBox = 0; }
}

void AddVoice(const std::string& row, const std::string& engine, float turbo, float gain, float spool) {
    VoiceRow v; v.row = row; v.engineName = engine; v.turbo = turbo; v.gain = gain; v.spool = spool;
    g_voices.push_back(v);
}
int Voices() { return (int)g_voices.size(); }
void AddDumpOnly(const std::string& row, bool liftAxleUp) {
    g_dumpOnly.push_back(row);
    if (liftAxleUp) g_liftUp.push_back(row);
}
int DumpOnly() { return (int)g_dumpOnly.size(); }

void Init(std::uint8_t* ib, LogFn log) {
    Log = log;
    g_ib = ib;
    DrawItem = (DrawItemFn)(ib + RVA_DRAWITEM);
    HudRow = (HudRowFn)(ib + 0x12B4E50); HintVec = (HintVecFn)(ib + 0x12B1650);
    VecFree = (FreeFn)(ib + 0x12B15E0); StrFree = (FreeFn)(ib + 0x1AF9CD0);
}
void Voice(std::uintptr_t rec, std::uintptr_t audio) { VoiceFor(rec, audio); }
void SetMask(void* orig) { OrigMask = (MaskFn)orig; }
std::uint64_t MaskOrig(std::uintptr_t m, std::uint32_t id) { return OrigMask(m, id); }
std::uint64_t DrawItemOrig(std::uintptr_t m, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9) { return DrawItem(m, item, mode, r9); }
namespace {
using CabDrawFn = std::uint64_t (*)(std::uint8_t*, void*, void*);
using CamFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
CabDrawFn g_cabDraw = nullptr;
CamFn g_cam = nullptr;
}
void SetCab(void* drawFn, void* camFn) { g_cabDraw = (CabDrawFn)drawFn; g_cam = (CamFn)camFn; }
CabDrawFn CabDraw() { return g_cabDraw; }
CamFn Cam() { return g_cam; }
}  // namespace kit::models

// the draw-item routine's entry (KitItemSpyThunk): moving parts of mods' machines, then the mods' draw_item
extern "C" void KitItemSpy(std::uintptr_t obj, std::uint8_t* item) {
    if (!obj || !item) return;
    kit::models::PoseItem(obj, item);
    ml::DrawItem(obj, item);
}
// the render lambda's call of the cab screen draw (0x796A2A) and the main loop's call of the camera update (0x7C9336)
extern "C" std::uint64_t KitCabScreenCall(std::uint8_t* obj, void* a, void* b) {
    ml::CabScreen(obj, a, b, 0);
    std::uint64_t r = kit::models::CabDraw()(obj, a, b);
    ml::CabScreen(obj, a, b, 1);
    return r;
}
extern "C" std::uint64_t KitCabCamCall(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t cam,
                                       std::uint64_t e, std::uint64_t f, std::uint64_t g) {
    ml::Camera((std::uintptr_t)cam);
    return kit::models::Cam()(a, b, c, cam, e, f, g);
}

extern "C" int KitTrailerIndex(const void* name, const std::uintptr_t* sp, int idx) {
    __try { return kit::models::TrailerIndexGuarded(name, sp, idx); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return idx;
}
extern "C" std::uint64_t KitTractorDraw(std::uintptr_t machine, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9, std::uintptr_t rsp) {
    return kit::models::TractorDrawEntry(machine, item, mode, r9, rsp);
}
// the trailer draw's call of the draw-item routine (0x3F8E0C): the water tanks' jets, then the mods' trailer_item
extern "C" std::uint64_t KitTrailerDraw(std::uintptr_t machine, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9) {
    kit::water::TrailerItem(machine, item);
    ml::TrailerItem(machine, item);
    return kit::models::DrawItemOrig(machine, item, mode, r9);
}
// the trailer's soil mask (vtable slot 29): the game's, then each mod's trailer_mask
extern "C" std::uint64_t KitTrailerMask(std::uintptr_t machine, std::uint32_t bodyId) {
    std::uint64_t v = kit::models::MaskOrig(machine, bodyId);
    return ml::TrailerMask(machine, bodyId, v);
}
// after 0xA321A0's call 0xA32351 (KitVoiceThunk): rec = a machine's engine sound record, audio = the audio
extern "C" void KitVoice(std::uintptr_t rec, std::uintptr_t audio) {
    __try { kit::models::Voice(rec, audio); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// just before PhysicsSystem::Update (KitStepThunk, kit_thunks.asm): physics_step
// dt: PhysicsSystem::Update's own (xmm1, kept by the thunk)
extern "C" void KitPreStep(std::uintptr_t phys, float dt) { if (phys) { kit::stable::Step(phys, dt); ml::PhysicsStep(phys); } }
// the machine panel after its DIFF row (0x128C4B9, rbx = the HUD lambda's captures): machine_panel
extern "C" void KitHudRows(std::uintptr_t captures) { ml::MachinePanel(captures); }
