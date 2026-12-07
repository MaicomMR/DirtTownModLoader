// Roll help for heavy machines: catalog rows with anti_tip = true (see kit_stable.cpp).
#pragma once
#include <cstdint>
#include <string>

namespace kit::stable {
using LogFn = void (*)(const char*, ...);
// a catalog row with anti_tip = true: machines named <row> / <row>_N (before Init); strength 1 = normal
void Add(const std::string& row, float strength);
int Count();
void Init(std::uint8_t* ib, LogFn log);
// the game thread, once a tick (the springs hook): finds each machine's body and the ground under it
void Tick(std::uintptr_t site);
// just before PhysicsSystem::Update (the physics_step hook): eases the roll of the bodies Tick found
void Step(std::uintptr_t phys, float dt);
// kit_cmd.txt "antitip ...": tests and tuning
void Cmd(std::uintptr_t site, const char* line);
}
