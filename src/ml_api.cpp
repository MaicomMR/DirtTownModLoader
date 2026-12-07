// sdk/modloader.h, the loader's side: what code mods get (see ml_api.h).
#include "ml_api.h"
#include "mod_config.h"
#include "kit_bring.h"
#include "kit_notice.h"
#include "kit_spawner.h"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>

extern "C" std::uint8_t g_modMouse = 0;

namespace ml {
namespace {
LogFn Log = [](const char*, ...) {};
std::uint8_t* g_game = nullptr;

const char* const kNames[ML_EVENT_COUNT] = { "", "tick", "frame", "draw_item", "trailer_item", "trailer_mask",
                                             "physics_step", "machine_panel", "cab_screen", "camera" };
bool g_wanted[ML_EVENT_COUNT] = {};
bool g_avail[ML_EVENT_COUNT] = {};

// subscribers: appended on the loading thread, read on the game's threads (the count goes up after the slot is set)
constexpr int kMax = 16;
struct Sub { void* fn; char mod[40]; std::atomic<int> faults; std::atomic<bool> off; };
Sub g_subs[ML_EVENT_COUNT][kMax];
std::atomic<int> g_nsubs[ML_EVENT_COUNT];
std::mutex g_subLock;

void Fault(Sub& s, int ev, DWORD code) {
    int n = ++s.faults;
    if (n <= 3) Log("%s: fault %08lX in its %s callback", s.mod, code, kNames[ev]);
    if (n == 5) { s.off = true; Log("%s: its %s callback faulted 5 times: no longer called", s.mod, kNames[ev]); }
}
template <class F> void Each(int ev, F call) {
    int n = g_nsubs[ev].load(std::memory_order_acquire);
    for (int i = 0; i < n; i++) {
        Sub& s = g_subs[ev][i];
        if (!s.off) call(s);
    }
}
// one guarded call per signature (no C++ objects with destructors in these frames)
void C1(Sub& s, int ev, std::uintptr_t a) {
    __try { ((void (*)(std::uintptr_t))s.fn)(a); } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(s, ev, GetExceptionCode()); }
}
void C2(Sub& s, int ev, std::uintptr_t a, std::uint8_t* b) {
    __try { ((void (*)(std::uintptr_t, std::uint8_t*))s.fn)(a, b); } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(s, ev, GetExceptionCode()); }
}
std::uint64_t CMask(Sub& s, int ev, std::uintptr_t t, std::uint32_t b, std::uint64_t m) {
    __try { return ((std::uint64_t (*)(std::uintptr_t, std::uint32_t, std::uint64_t))s.fn)(t, b, m); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Fault(s, ev, GetExceptionCode()); }
    return m;
}
void CCab(Sub& s, int ev, std::uint8_t* o, void* a, void* b, int after) {
    __try { ((void (*)(std::uint8_t*, void*, void*, int))s.fn)(o, a, b, after); } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(s, ev, GetExceptionCode()); }
}

// ---- keys and settings
std::map<std::string, bool> g_keyWas;                    // "mod|name" -> down at the last KeyPressed
std::mutex g_keyLock;
bool OurWindow() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }

void ApiLog(const char* mod, const char* fmt, ...) {
    char b[1024];
    va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    Log("%s: %s", mod ? mod : "?", b);
}
int ApiSubscribe(const char* mod, int ev, void* fn) {
    if (ev <= 0 || ev >= ML_EVENT_COUNT || !fn) return 0;
    if (!g_avail[ev]) {
        Log("%s: asked for the %s event, which is not in (mod.toml events = [...] must name it, or the game's code there "
            "is not what this loader knows)", mod ? mod : "?", kNames[ev]);
        return 0;
    }
    std::lock_guard<std::mutex> lk(g_subLock);
    int n = g_nsubs[ev].load();
    if (n >= kMax) return 0;
    Sub& s = g_subs[ev][n];
    s.fn = fn; snprintf(s.mod, sizeof s.mod, "%s", mod ? mod : "?"); s.faults = 0; s.off = false;
    g_nsubs[ev].store(n + 1, std::memory_order_release);
    return 1;
}
int ApiKeyHeld(const char* mod, const char* name) { return OurWindow() && cfg::Held(cfg::Key(mod, name)) ? 1 : 0; }
int ApiKeyPressed(const char* mod, const char* name) {
    bool down = OurWindow() && cfg::Held(cfg::Key(mod, name));
    std::lock_guard<std::mutex> lk(g_keyLock);
    bool& was = g_keyWas[std::string(mod) + "|" + name];
    bool p = down && !was;
    was = down;
    return p ? 1 : 0;
}
int Copy(const std::string& s, char* out, int n) {
    if (!out || n <= 0) return (int)s.size();
    snprintf(out, (size_t)n, "%s", s.c_str());
    return (int)s.size();
}
int ApiKeyName(const char* mod, const char* name, char* out, int n) { return Copy(cfg::Name(cfg::Key(mod, name)), out, n); }
int ApiSetting(const char* mod, const char* name, char* out, int n) { return Copy(cfg::Get(mod, name), out, n); }
int ApiSetSetting(const char* mod, const char* name, const char* value) { return cfg::Set(mod, name, value ? value : "") ? 1 : 0; }

// ---- the paper HUD
struct CardBuf { ULONGLONG seen = 0; char title[48] = "", state[112] = "", key[3][16] = {}, what[3][56] = {}, hint[96] = ""; int keys = 0; };
CardBuf g_cards[4];
SRWLOCK g_cardLock = SRWLOCK_INIT;
char g_toast[128] = "";
unsigned g_toastId = 0, g_toastTaken = 0;
SRWLOCK g_toastLock = SRWLOCK_INIT;
std::map<std::string, bool> g_mouse;
std::mutex g_mouseLock;

void ApiCard(const MLCard* c) {
    if (!c || !c->title) return;
    AcquireSRWLockExclusive(&g_cardLock);
    ULONGLONG now = GetTickCount64();
    CardBuf* slot = nullptr;
    for (auto& b : g_cards) if (!strcmp(b.title, c->title)) slot = &b;            // the same card again: in place
    if (!slot) for (auto& b : g_cards) if (now - b.seen > 300) { slot = &b; break; }
    if (slot) {
        CardBuf& b = *slot;
        snprintf(b.title, sizeof b.title, "%s", c->title);
        snprintf(b.state, sizeof b.state, "%s", c->state ? c->state : "");
        snprintf(b.hint, sizeof b.hint, "%s", c->hint ? c->hint : "");
        b.keys = c->keys < 0 ? 0 : c->keys > 3 ? 3 : c->keys;
        for (int i = 0; i < b.keys; i++) {
            snprintf(b.key[i], sizeof b.key[i], "%s", c->key[i] ? c->key[i] : "");
            snprintf(b.what[i], sizeof b.what[i], "%s", c->what[i] ? c->what[i] : "");
        }
        b.seen = now;
    }
    ReleaseSRWLockExclusive(&g_cardLock);
}
void ApiToast(const char* t) {
    if (!t || !*t) return;
    AcquireSRWLockExclusive(&g_toastLock);
    snprintf(g_toast, sizeof g_toast, "%s", t);
    g_toastId++;
    ReleaseSRWLockExclusive(&g_toastLock);
}
void ApiFreeMouse(const char* mod, int on) {
    std::lock_guard<std::mutex> lk(g_mouseLock);
    g_mouse[mod ? mod : "?"] = on != 0;
    bool any = false;
    for (auto& [k, v] : g_mouse) any |= v;
    g_modMouse = any ? 1 : 0;
}
int ApiImGui(MLImGui* out) { return out && kit::spawner::ImGuiInfo(out) ? 1 : 0; }
float ApiNoticeBottom() { return ModLoaderNoticeBottom(); }

// ---- the site
template <class T> T At(std::uintptr_t a) { return *(const T*)a; }
std::uintptr_t ControlledImpl(std::uintptr_t s) {
    int seat = At<int>(s + 0x152EC);
    std::uintptr_t b = At<std::uintptr_t>(s + 0x14EE0), e = At<std::uintptr_t>(s + 0x14EE8);
    if (seat < 0 || !b || e < b || (e - b) / 8 > 4096 || (std::uint64_t)seat >= (e - b) / 8) return 0;
    return At<std::uintptr_t>(b + (std::uint64_t)seat * 8);
}
std::uintptr_t ApiControlled(std::uintptr_t s) {
    if (!s) return 0;
    __try { return ControlledImpl(s); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool MachPos(std::uintptr_t m, double c3[3]) {             // any machine's position (vtable slot 22)
    alignas(32) double c[4] = {};
    __try { (*(void* (***)(double*, std::uintptr_t))m)[22](c, m); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!std::isfinite(c[0]) || !std::isfinite(c[1]) || !std::isfinite(c[2])) return false;
    c3[0] = c[0]; c3[1] = c[1]; c3[2] = c[2];
    return true;
}
int ApiPlayerPos(std::uintptr_t s, double xyz[3]) {
    if (!s || !xyz) return 0;
    std::uintptr_t m = ApiControlled(s);
    if (m && MachPos(m, xyz)) return 1;                     // seated: the machine; on foot: the figure
    double x = 0, z = 0; std::uintptr_t d = 0;
    if (!kit::bring::Where(s, x, z, d)) return 0;
    xyz[0] = x; xyz[1] = 0; xyz[2] = z;
    return 1;
}
int MachineNameImpl(std::uintptr_t m, char* out, int n) {
    struct Str { const char* p; std::uint64_t n; };
    auto s = (const Str*)(m + 8);
    if (!s->p || s->n > 200) return 0;
    snprintf(out, (size_t)n, "%.*s", (int)s->n, s->p);
    return (int)s->n;
}
int ApiMachineName(std::uintptr_t m, char* out, int n) {
    if (!m || !out || n <= 0) return 0;
    out[0] = 0;
    __try { return MachineNameImpl(m, out, n); } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}

MLApi g_api{};
}  // namespace

void Init(std::uint8_t* game, LogFn log) {
    if (log) Log = log;
    g_game = game;
    g_api.version = ML_API_VERSION;
    g_api.loader_version = ModLoaderVersion();
    g_api.game = game;
    g_api.Log = &ApiLog; g_api.Subscribe = &ApiSubscribe;
    g_api.KeyHeld = &ApiKeyHeld; g_api.KeyPressed = &ApiKeyPressed; g_api.KeyName = &ApiKeyName;
    g_api.Setting = &ApiSetting; g_api.SetSetting = &ApiSetSetting;
    g_api.Card = &ApiCard; g_api.Toast = &ApiToast; g_api.FreeMouse = &ApiFreeMouse; g_api.ImGui = &ApiImGui;
    g_api.NoticeBottom = &ApiNoticeBottom;
    g_api.Controlled = &ApiControlled; g_api.PlayerPos = &ApiPlayerPos; g_api.MachineName = &ApiMachineName;
}

void Declare(const std::string& mod, const std::vector<std::string>& events) {
    std::string ok;
    for (auto& e : events) {
        int i = 1;
        while (i < ML_EVENT_COUNT && e != kNames[i]) i++;
        if (i == ML_EVENT_COUNT) { Log("%s: mod.toml events: \"%s\" is no event this loader knows: skipped", mod.c_str(), e.c_str()); continue; }
        g_wanted[i] = true;
        ok += (ok.empty() ? "" : ", ") + e;
    }
    if (!ok.empty()) Log("%s: events %s", mod.c_str(), ok.c_str());
}
bool Wants(int ev) { return ev > 0 && ev < ML_EVENT_COUNT && g_wanted[ev]; }
void SetAvailable(int ev, bool on) { if (ev > 0 && ev < ML_EVENT_COUNT) g_avail[ev] = on; }

void Tick(std::uintptr_t site) { Each(ML_TICK, [&](Sub& s) { C1(s, ML_TICK, site); }); }
void Frame(std::uintptr_t site) { Each(ML_FRAME, [&](Sub& s) { C1(s, ML_FRAME, site); }); }
void DrawItem(std::uintptr_t obj, std::uint8_t* item) { Each(ML_DRAW_ITEM, [&](Sub& s) { C2(s, ML_DRAW_ITEM, obj, item); }); }
void TrailerItem(std::uintptr_t t, std::uint8_t* item) { Each(ML_TRAILER_ITEM, [&](Sub& s) { C2(s, ML_TRAILER_ITEM, t, item); }); }
std::uint64_t TrailerMask(std::uintptr_t t, std::uint32_t body, std::uint64_t mask) {
    Each(ML_TRAILER_MASK, [&](Sub& s) { mask = CMask(s, ML_TRAILER_MASK, t, body, mask); });
    return mask;
}
void PhysicsStep(std::uintptr_t phys) { Each(ML_PHYSICS_STEP, [&](Sub& s) { C1(s, ML_PHYSICS_STEP, phys); }); }
void MachinePanel(std::uintptr_t cap) { Each(ML_MACHINE_PANEL, [&](Sub& s) { C1(s, ML_MACHINE_PANEL, cap); }); }
void CabScreen(std::uint8_t* o, void* a, void* b, int after) { Each(ML_CAB_SCREEN, [&](Sub& s) { CCab(s, ML_CAB_SCREEN, o, a, b, after); }); }
void Camera(std::uintptr_t cam) { Each(ML_CAMERA, [&](Sub& s) { C1(s, ML_CAMERA, cam); }); }

int Cards(MLCard* out, int max) {
    static CardBuf copy[4];
    int n = 0;
    AcquireSRWLockShared(&g_cardLock);
    ULONGLONG now = GetTickCount64();
    for (auto& b : g_cards) if (b.seen && now - b.seen <= 300 && n < max && n < 4) copy[n++] = b;
    ReleaseSRWLockShared(&g_cardLock);
    for (int i = 0; i < n; i++) {
        CardBuf& b = copy[i];
        MLCard& c = out[i];
        c.title = b.title; c.state = b.state; c.hint = b.hint[0] ? b.hint : nullptr; c.keys = b.keys;
        for (int k = 0; k < 3; k++) { c.key[k] = b.key[k]; c.what[k] = b.what[k]; }
    }
    return n;
}
const char* TakeToast() {
    static char t[128];
    const char* r = nullptr;
    AcquireSRWLockExclusive(&g_toastLock);
    if (g_toastId != g_toastTaken) { g_toastTaken = g_toastId; snprintf(t, sizeof t, "%s", g_toast); r = t; }
    ReleaseSRWLockExclusive(&g_toastLock);
    return r;
}
}  // namespace ml

extern "C" const MLApi* ModLoaderApi(int version) {
    if (version < 1 || version > ML_API_VERSION) return nullptr;
    return &ml::g_api;
}
