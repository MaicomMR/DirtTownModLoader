// The water tanks: the HT75 box and catalog rows with water_tank = true (see kit_water.cpp). kit.cpp puts the jumps into the game's code.
#pragma once
#include <cstdint>
#include <string>

extern "C" void KitSprings(std::uintptr_t session);                 // replaces the game's two calls of its springs
extern "C" std::uint64_t KitDrawItem(std::uintptr_t box, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9);
extern "C" void KitGauge();                                         // inside the game's ImGui frame (KitHudThunk)

namespace kit::water {
// checks the game's routines the water code uses; false = leave the game's code alone
bool Init(std::uint8_t* ib, bool gauge);
// a catalog row with water_tank = true: trailers named <row> / <row>_N are water tankers (before Init)
void AddTank(const std::string& row);
int Tanks();
// a trailer's draw item (from kit_models.cpp's trailer draw hook): hides the tanker's jet parts but the one pouring
void TrailerItem(std::uintptr_t machine, std::uint8_t* item);
// the tank of what you drive, for the paper HUD (kit_spawner.cpp): false when you drive no tank
struct GaugeInfo { const char* title; float vol, cap; bool fill, pour; };
bool GaugeNow(GaugeInfo& g);
// a passing note (nullptr when none); *id goes up with every new note
const char* NoteText(unsigned* id);
}
