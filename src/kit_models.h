// Moving parts and our own trailers for any mod's machines, asked for by part names in a model or keys of a catalog
// row; the hooks that hand trailer draws, soil masks, physics steps and machine panels to code mods. See
// kit_models.cpp.
#pragma once
#include "kit.h"
#include <cstdint>
#include <string>

namespace kit::models {
// a trailer of a mod: machines named <row> or <row>_N use the spec in machines/tractor.toml's [trailer] files
// whose name is `spec` and whose [frame] eye is `eye`
void AddTrailer(const std::string& row, const std::string& spec, const float eye[3]);
int Trailers();
// reads name = "..." (before the first table) and [frame] eye = [x, y, z] of a trailer file
bool TrailerInfo(const std::string& toml, std::string& name, float eye[3]);
// catalog voice = "<engine>" (an audio.toml engine: "hauler"), voice_turbo / voice_gain (x) and voice_spool (s)
void AddVoice(const std::string& row, const std::string& engine, float turbo, float gain, float spool);
int Voices();
// catalog dump_only = true (a hook truck that only tips its body), lift_axle_up = true (its lift axle starts up)
void AddDumpOnly(const std::string& row, bool liftAxleUp);
int DumpOnly();

void Init(std::uint8_t* ib, LogFn log);
int TrailerIndexGuarded(const void* name, const std::uintptr_t* sp, int idx);
std::uint64_t TractorDrawEntry(std::uintptr_t m, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9, std::uintptr_t rsp);
// every draw item (the draw-item routine's entry): hh_* cab parts, hh_stageN hoist stages... of any machine
void PoseItem(std::uintptr_t obj, std::uint8_t* item);
std::uint64_t DrawItemOrig(std::uintptr_t m, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9);
void SetMask(void* orig);
std::uint64_t MaskOrig(std::uintptr_t m, std::uint32_t bodyId);
// a dump-only hook truck: the hook truck's update (vtable slot) pins its lock first; the hook truck rows of the
// machine panel (calls of the row routine; *capSlot = the HUD lambda's captures) show BED only
void HookliftUpdate(std::uintptr_t m, std::uintptr_t site, float dt, std::uintptr_t input);
void SetHookliftUpdate(void* orig);
void ArmRow(std::uintptr_t panel, const char* id, const char* label, std::uint64_t active, const char* value,
            std::uint64_t binding, void* hints);
void SetArmRows(std::uint64_t* capSlot);
// once a frame on the game thread: mod_loader.ini "tailgate lock" (Y) in any hook truck locks or lets go the tailgate
// of the body it carries, through the game's own Tailgate lock routine (the game ships that action with no key)
void TailgateKey(std::uintptr_t site);
void Voice(std::uintptr_t rec, std::uintptr_t audio);
// the game's cab screen draw and camera update (the cab_screen and camera events)
void SetCab(void* drawFn, void* camFn);
}  // namespace kit::models

extern "C" int KitTrailerIndex(const void* name, const std::uintptr_t* tractorSpec, int index);
extern "C" std::uint64_t KitTractorDraw(std::uintptr_t machine, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9,
                                        std::uintptr_t drawRsp);
extern "C" std::uint64_t KitTrailerDraw(std::uintptr_t machine, std::uint8_t* item, std::uint64_t mode, std::uint64_t r9);
extern "C" void KitHudRows(std::uintptr_t captures);
extern "C" void KitVoice(std::uintptr_t rec, std::uintptr_t audio);
extern "C" void KitPreStep(std::uintptr_t phys, float dt);
extern "C" std::uint64_t KitTrailerMask(std::uintptr_t machine, std::uint32_t bodyId);
extern "C" void KitItemSpy(std::uintptr_t obj, std::uint8_t* item);
extern "C" std::uint64_t KitCabScreenCall(std::uint8_t* obj, void* a, void* b);
extern "C" std::uint64_t KitCabCamCall(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t cam,
                                       std::uint64_t e, std::uint64_t f, std::uint64_t g);
