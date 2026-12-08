// The loader's spawner: a sheet of the game's paper listing every catalog row (the game's and the mods'),
// drawn in the game's own ImGui frame with the game's fonts. It replaces the kit's F6 menu. See kit_spawner.cpp.
#pragma once
#include "kit.h"
#include "../sdk/modloader.h"
#include <cstdint>
#include <string>
#include <vector>

namespace kit::spawner {
// ib = the game's image, rows = the live catalog (0x20 bytes a row), n rows, modOf[i] = the mod a row comes
// from ("" for the game's), order = the kit menu's order(rcx = row, edx = flags, rbx = site).
// False (and the kit's F6 menu stays) when the game's ImGui is not the one this was built against.
bool Init(uint8_t* ib, const uint8_t* rows, uint32_t n, const std::vector<std::string>& modOf, const std::vector<std::string>& clsOf,
          void* order, LogFn log);
// the light hooks of a newer game (kit.cpp PatchLight): where that build keeps its ImGui
struct LightImGui { uint32_t gimgui, alloc_fn, free_fn, alloc_user, set_next_size, create_ctx; };
bool InitLight(uint8_t* ib, const LightImGui& a, LogFn log);
void LightSheet(bool on);                               // the sheet on the light build (F10): kit::bring has this build
bool LightSheetOn();
uint32_t GImGuiRva();
bool On();
uint8_t* Image();                                       // the game's image (null before Init)
const char* KeyName();
// the game's ImGui for a code mod's ML_FRAME (false outside a frame or before the fonts are found)
bool ImGuiInfo(MLImGui* out);
}

extern "C" void KitSpawnerFrame(std::uintptr_t site);   // once a frame, in the game's ImGui frame (kit_thunks.asm)
extern "C" std::uint8_t g_spawnerOpen;                  // the sheet is out: the mouse is the UI's
