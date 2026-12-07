// The forward station's board lists every catalog row, mods' machines too (see kit_board.cpp). kit.cpp calls Patch
// after the catalog is in place.
#pragma once
#include <cstdint>

namespace kit::board {
using LogFn = void (*)(const char*, ...);
// cat = the kit's catalog (n rows of 0x20); stub = 0x60 bytes of code memory within 2 GB of the game. false = the
// board keeps its 40 rows (nothing changed)
bool Patch(std::uint8_t* ib, const std::uint8_t* cat, std::uint32_t n, std::uint8_t* stub, LogFn log);
}
