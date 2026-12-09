#include "kit_excavator.h"
#include "../sdk/modloader.h"
#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

extern "C" const MLApi* ModLoaderApi(int version);

namespace kit::excavator {
namespace {
// This build's native loose excavator attachment factory and planing spec cache.
constexpr uint32_t MakeAt = 0xE5D820, GetAt = 0xE4FE00, LoadAt = 0x220600;
constexpr uint32_t MakeCalls[] = {0xE5EAFE, 0xEA7E40, 0xF9338A};
constexpr uint32_t GetCall = 0xE5D8C6, LoadCall = 0xE513AF;
constexpr uint32_t SpecSlot = 0x120B8;
constexpr uint32_t PathAt = 0x127EC60, DestroyStringAt = 0x1AFC710, ReleaseAt = 0x1ABA6C0;

struct GameString {
    const char* data;
    uint64_t size;
    union { uint64_t capacity; char shortBuffer[16]; };
};
struct SharedSpec { void* spec; void* control; };
using MakeFn = void* (*)(uint8_t*, const GameString*, GameString*, void*, void*);
using GetFn = void* (*)(void*, uint8_t*, const GameString*, void*);
using LoadFn = void* (*)(void*, const GameString*, const GameString*);
using PathFn = void* (*)(GameString*, const char*);
using DestroyStringFn = void (*)(GameString*);
using ReleaseFn = void (*)(void*);

MakeFn makeNative[3];
GetFn getNative;
LoadFn loadNative;
PathFn makePath;
DestroyStringFn destroyString;
ReleaseFn release;
LogFn logLine;
std::vector<Bucket> variants;
std::vector<Bucket> empty;
bool active = false;
thread_local const Bucket* pending = nullptr;
thread_local const Bucket* specOverride = nullptr;

std::string_view View(const GameString* s) {
    return s && s->data && s->size < 64 ? std::string_view(s->data,s->size) : std::string_view{};
}

template <size_t Call>
void* MakeBucket(uint8_t* site, const GameString* kind, GameString* name, void* row, void* carrier) {
    const auto saved = pending;
    pending = nullptr;
    if (active && View(kind) == "planing_bucket") {
        const auto label = View(name);
        for (const auto& variant : variants) {
            if (label == variant.id || (label.starts_with(variant.id) && label[variant.id.size()] == '_')) {
                pending = &variant;
                break;
            }
        }
    }
    void* result = makeNative[Call](site,kind,name,row,carrier);
    pending = saved;
    return result;
}

void* SelectSpec(void* out, uint8_t* site, const GameString* kind, void* carrier) {
    if (!pending) return getNative(out,site,kind,carrier);
    // Let the game allocate and initialize the spec, then restore its vanilla cached entry.
    auto& slot = *reinterpret_cast<SharedSpec*>(site + SpecSlot);
    const SharedSpec stock = slot;
    const auto previous = specOverride;
    slot = {};
    specOverride = pending;
    void* result = getNative(out,site,kind,carrier);
    specOverride = previous;
    const auto custom = slot;
    slot = stock;
    if (custom.control) release(custom.control);
    return result;
}

void* LoadSpec(void* out, const GameString* base, const GameString* overlay) {
    if (!specOverride) return loadNative(out,base,overlay);
    GameString path{};
    makePath(&path,specOverride->spec.c_str());
    auto* result = loadNative(out,base,&path);
    logLine("excavator buckets: loaded %s",specOverride->id.c_str());
    destroyString(&path);
    return result;
}
}

bool AddBucket(Bucket bucket) {
    const auto& id = bucket.id;
    // Any lower-case id: the game names a spawned bucket <id>_<n> (15 letters at most), so ids stay at 12 and may
    // not be the start of the game's own bucket names (planing_bucket_<n>) or of another mod's id.
    if (id.size() < 2 || id.size() > 12 || bucket.display.empty() || std::string_view("planing_bucket").starts_with(id) ||
        std::any_of(variants.begin(),variants.end(),[&](const auto& x){ return x.id.starts_with(id) || id.starts_with(x.id); }) ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") != std::string::npos ||
        std::any_of(variants.begin(),variants.end(),[&](const auto& x){ return x.id == id; })) return false;
    variants.push_back(std::move(bucket));
    return true;
}

const std::vector<Bucket>& Buckets() { return active ? variants : empty; }

void Init(uint8_t* image, const char* build, LogFn log) {
    if (variants.empty() || std::strcmp(build,"6567e33bb70c") != 0) return;
    logLine = log;
    const auto* api = ModLoaderApi(ML_API_VERSION);
    makePath = reinterpret_cast<PathFn>(image+PathAt);
    destroyString = reinterpret_cast<DestroyStringFn>(image+DestroyStringAt);
    release = reinterpret_cast<ReleaseFn>(image+ReleaseAt);
    // If any hook is unavailable, entries are omitted and installed hooks pass through.
    const bool ok = api &&
        api->HookCall("excavator buckets",MakeCalls[0],MakeAt,(void*)&MakeBucket<0>,(void**)&makeNative[0]) &&
        api->HookCall("excavator buckets",MakeCalls[1],MakeAt,(void*)&MakeBucket<1>,(void**)&makeNative[1]) &&
        api->HookCall("excavator buckets",MakeCalls[2],MakeAt,(void*)&MakeBucket<2>,(void**)&makeNative[2]) &&
        api->HookCall("excavator buckets",GetCall,GetAt,(void*)&SelectSpec,(void**)&getNative) &&
        api->HookCall("excavator buckets",LoadCall,LoadAt,(void*)&LoadSpec,(void**)&loadNative);
    active = ok;
    log("excavator buckets: %zu declared, F10 integration %s",variants.size(),ok ? "on" : "unavailable");
}
}
