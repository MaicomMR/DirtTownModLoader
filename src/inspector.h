// The inspector, F6: the site's machines and their memory, live (inspector.cpp, docs/INSPECTOR.md).
#pragma once
#include <cstdint>
namespace inspector {
void Init(std::uint8_t* game, void (*log)(const char*, ...));
bool Poll(bool foreground);                               // reads the key once a frame; true while the window is open
void Frame(std::uintptr_t site);                          // draws it, inside the game's ImGui frame
}
