#include "../../../sdk/modloader.h"
#include "../../../sdk/vehicle_wheels.h"
#include "wheel_access.h"
#include <cstdio>
#include <cstring>

static const char* const MOD = "vehicle_wheels";
static const MLApi* api;
static const MLLuau* lua;
using StepInterface = std::uintptr_t (*)(void*, const char*);
static StepInterface step_interface;
static bool logged_first_write;

// These guards are checked before registering any callable function. They are
// instructions from the installed build, not guessed Jolt class layouts.
static bool compatible_image() {
    if (!api->game || !api->game_id || std::strcmp(api->game_id, ML_VEHICLE_WHEELS_BUILD)) return false;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(api->game);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(api->game + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp != 0x6b1abb12
        || nt->OptionalHeader.SizeOfImage != 0x2173000) return false;
    const unsigned char guard[] = {
        0x53,0x48,0x83,0xec,0x20,0x48,0x89,0x54,0x24,0x38,0x48,0x89,0xcb,0xe8,0x3e,0xd4,
        0x49,0x01,0x48,0x8b,0x00,0x80,0x78,0x18,0x02,0x75,0x18,0x48,0x8b,0x10,0x48,0x85,
        0xd2,0x74,0x10,0x48,0x83,0x78,0x08,0x00,0x74,0x09,0x48,0x89,0xd0,0x48,0x83,0xc4,0x20,0x5b,0xc3
    };
    // Native pickup/common helper writes the angle in wheel 0 and wheel 1.
    const unsigned char writer[] = {
        0xc4,0xc1,0x7a,0x11,0x83,0xb4,0x00,0x00,0x00,
        0xc4,0xc1,0x7a,0x11,0x83,0x54,0x02,0x00,0x00
    };
    // Common contact calculation consumes the same per-wheel angle.
    const unsigned char consumer[] = {0xc4,0x41,0x32,0x59,0x9a,0xb4,0x00,0x00,0x00};
    return !std::memcmp(api->game + 0x396c00, guard, sizeof guard)
        && !std::memcmp(api->game + 0x34658d, writer, sizeof writer)
        && !std::memcmp(api->game + 0x3481f9, consumer, sizeof consumer);
}

// All native API calls that can raise a Lua error happen outside SEH. The
// memory-only helpers catch access faults without intercepting Lua unwinding.
static bool wheels_of(std::uintptr_t iface, std::uintptr_t& begin, std::size_t& count) {
    __try {
        const auto machine = *reinterpret_cast<const std::uintptr_t*>(iface + 8);
        if (!machine || *reinterpret_cast<const unsigned char*>(machine + 0xa0)) return false; // copies are read-only
        begin = *reinterpret_cast<const std::uintptr_t*>(machine + vehicle_wheels::vector_offset);
        const auto end = *reinterpret_cast<const std::uintptr_t*>(machine + vehicle_wheels::vector_offset + 8);
        return vehicle_wheels::valid_vector(begin, end, count);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool access_angle(std::uintptr_t begin, std::size_t index, float& value, bool write) {
    __try {
        if (write) vehicle_wheels::write_angle(reinterpret_cast<unsigned char*>(begin), index, value);
        else value = vehicle_wheels::read_angle(reinterpret_cast<const unsigned char*>(begin), index);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int WheelCount(void* L) {
    const auto iface = step_interface(L, "vehicle.wheel_count");
    std::uintptr_t begin = 0; std::size_t count = 0;
    if (!wheels_of(iface, begin, count)) return lua->error(L, "vehicle.wheel_count: invalid or absent physical wheels");
    lua->pushinteger(L, static_cast<int>(count));
    return 1;
}

static int WheelSteer(void* L) {
    const int index = lua->checkinteger(L, 1);
    const auto iface = step_interface(L, "vehicle.wheel_steer");
    std::uintptr_t begin = 0; std::size_t count = 0; float angle = 0;
    if (!wheels_of(iface, begin, count) || !vehicle_wheels::valid_index(index, count))
        return lua->error(L, "vehicle.wheel_steer: wheel index is outside this machine's wheel block");
    if (!access_angle(begin, std::size_t(index - 1), angle, false) || !vehicle_wheels::valid_angle(angle))
        return lua->error(L, "vehicle.wheel_steer: wheel angle could not be read safely");
    lua->pushnumber(L, angle);
    return 1;
}

static int SetWheelSteer(void* L) {
    const int index = lua->checkinteger(L, 1);
    const double requested = lua->checknumber(L, 2);
    if (!vehicle_wheels::valid_angle(requested))
        return lua->error(L, "vehicle.set_wheel_steer: radians must be finite and within -pi/2..pi/2");
    const auto iface = step_interface(L, "vehicle.set_wheel_steer");
    std::uintptr_t begin = 0; std::size_t count = 0;
    if (!wheels_of(iface, begin, count) || !vehicle_wheels::valid_index(index, count))
        return lua->error(L, "vehicle.set_wheel_steer: wheel index is outside this machine's wheel block");
    float angle = static_cast<float>(requested);
    if (!access_angle(begin, std::size_t(index - 1), angle, true))
        return lua->error(L, "vehicle.set_wheel_steer: wheel angle could not be written safely");
    if (!logged_first_write) {
        logged_first_write = true;
        api->Log(MOD, "first physical wheel steering applied through step(dt); %zu hubs", count);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    api = MLBind();
    if (!api || api->version < 4) return TRUE;
    lua = api->luau;
    if (!lua || !lua->error || !lua->checkinteger || !lua->checknumber || !lua->pushnumber || !lua->pushinteger) {
        api->Log(MOD, "disabled: the loader did not resolve the Luau API");
        return TRUE;
    }
    if (!compatible_image()) {
        api->Log(MOD, "disabled: unsupported build or native byte guards differ; expected %s", ML_VEHICLE_WHEELS_BUILD);
        return TRUE;
    }
    step_interface = reinterpret_cast<StepInterface>(api->game + 0x396c00);
    const bool count = api->LuauFunction(MOD, ML_VEHICLE_WHEELS_LIBRARY, "wheel_count", &WheelCount) != 0;
    const bool get = api->LuauFunction(MOD, ML_VEHICLE_WHEELS_LIBRARY, "wheel_steer", &WheelSteer) != 0;
    const bool set = api->LuauFunction(MOD, ML_VEHICLE_WHEELS_LIBRARY, "set_wheel_steer", &SetWheelSteer) != 0;
    api->Log(MOD, "wheel API registration: count %d, get %d, set %d; build %s; no new code hooks",
             int(count), int(get), int(set), ML_VEHICLE_WHEELS_BUILD);
    return TRUE;
}
