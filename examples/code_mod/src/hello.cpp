// hello.cpp - a minimal code mod for the Dirt Town Mod Loader 2.0.
//
// Installed as mods\hello\ (hello.dll + mod.toml). Press the "say hello" key (Ctrl+H unless the player changed it in
// mod_configs\hello.ini) while in a site: a note at the top of the screen says where you are, and a paper card at
// the bottom shows the key for a few seconds.
#include "modloader.h"
#include <stdio.h>

static const char* const MOD = "hello";                  // the mod's folder name: mods\hello, mod_configs\hello.ini
static const MLApi* ml = 0;
static ULONGLONG g_cardUntil = 0;                         // show the card until then (GetTickCount64)

// ML_TICK: once per simulation step, on the game's main thread. Keep it short.
static void OnTick(uintptr_t site) {
    if (ml->KeyPressed(MOD, "say hello")) {
        double p[3];
        char text[120];
        if (ml->PlayerPos(site, p)) snprintf(text, sizeof text, "Hello from a mod! You are at x %.0f, z %.0f", p[0], p[2]);
        else snprintf(text, sizeof text, "Hello from a mod!");
        ml->Toast(text);

        char name[64] = "";
        uintptr_t m = ml->Controlled(site);                // the machine you drive, or your figure on foot
        if (m && ml->MachineName(m, name, sizeof name) > 0) ml->Log(MOD, "said hello; you control %s", name);
        else ml->Log(MOD, "said hello");
        g_cardUntil = GetTickCount64() + 4000;
    }
    if (GetTickCount64() < g_cardUntil) {                  // a card has to be handed in every tick it should show
        char key[24] = "";
        ml->KeyName(MOD, "say hello", key, sizeof key);
        MLCard c = {};
        c.title = "Hello";
        c.state = "The example code mod is running";
        c.keys = 1;
        c.key[0] = key;
        c.what[0] = "Say hello";
        c.hint = "mod_configs\\hello.ini changes the key";
        ml->Card(&c);
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    if (!(ml = MLBind())) return TRUE;                     // no Mod Loader 2.0: do nothing
    if (ml->Subscribe(MOD, ML_TICK, (void*)&OnTick)) {
        char key[24] = "";
        ml->KeyName(MOD, "say hello", key, sizeof key);
        ml->Log(MOD, "ready: %s says hello in a site", key[0] ? key : "(no key set)");
    } else
        ml->Log(MOD, "the tick event is not available (staging branch? events = [\"tick\"] in mod.toml?)");
    return TRUE;
}
