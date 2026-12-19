// Single Pass Lighting - single-pass lighting for Fallout: New Vegas 1.4.0.525.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only
//
// main.cpp   NVSE entry points and start-up
// support/   log and module lookup
// game/      the engine: addresses, data layouts, calls, hooks
// lighting/  the plugin's changes, built on game/ (see README.md):
//   single_pass  lit geometry loads on Lighting30 (one pass with all its lights) instead of ShadowLightShader
//   pass_lights  pass light sets are kept current (lightwatch.hpp), over-full passes keep their strongest lights
//                (lightorder.hpp), each shadow pass gets its own shadow light (shadowlights.hpp)
//   sort_skip    the engine's O(n^2) light list sort is skipped when every light fits a pass
//   light_cap    a Lighting30 pass holds up to 20 lights instead of 5
//   switch       gOptimize, the A/B switch
//   debug_view   debug build with a debug file present: hotkeys to recolour Lighting30 draws and log a frame's draws

#include "game/addresses.hpp"
#include "game/interface.hpp"
#include "game/shaders.hpp"
#include "lighting/debug_view.hpp"
#include "lighting/light_cap.hpp"
#include "lighting/pass_lights.hpp"
#include "lighting/shader_files.hpp"
#include "lighting/single_pass.hpp"
#include "lighting/sort_skip.hpp"
#include "lighting/switch.hpp"
#include "nvse/PluginAPI.h"
#include "support/log.hpp"
#include "support/modules.hpp"


namespace {

constexpr char kPluginName[] = "Single Pass Lighting";
constexpr uint32_t kPluginVersion = SPL_VERSION; // major * 100 + minor * 10 + patch, from VERSION (build.sh)

// Shown in the game's message menu once the interface exists (the main menu).
const char* gPendingMessage = nullptr;

// Turns single-pass lighting off for good: the debug view's F8 cannot turn it back on.
void TurnOff() {
    gOptimize = 0;
    gOptimizeLocked = true;
}

// All or nothing: converted geometry needs the pass light upkeep and the light cap, so a patch another plugin took
// first turns single-pass lighting off, every site checked before any is written. ClarifyShader goes last, since
// only it converts geometry. The sort skip is a speed-up only.
// gOptimize = 0 stops conversion, light upkeep and the sort skip; the Lighting30 fixes stay installed (geometry
// already converted needs them) and also apply to the geometry stock draws with Lighting30.
void InstallSinglePass() {
    if (const char* changed = game::ChangedSite())
        Log("Another plugin changed the %s: no patch made\n", changed);
    else if (lighting::InstallPassLights() && lighting::InstallLightCap() && lighting::InstallSinglePass()) {
        lighting::InstallSortSkip();
        return;
    }
    TurnOff();
    Log("Another plugin changed code single-pass lighting needs: single-pass lighting off\n");
    gPendingMessage = "Another plugin already changed code Single Pass Lighting needs. The game uses its stock "
                      "lighting; the log names the patch.";
}

// Each patch checks its target when installed, but a plugin loading later can still replace it. Every plugin has
// loaded by now and no geometry has, so losing a patch converted geometry needs turns single-pass lighting off
// before anything converts. Another plugin may also call on to this one's hook; that cannot be told apart, so the
// other patches are only logged.
void CheckPatches() {
    game::ReplacedPatch replaced;
    if (!game::FindReplacedPatch(replaced)) {
        Log("All patches intact after every plugin loaded\n");
        return;
    }
    char owner[MAX_PATH] = "unknown";
    if (!replaced.code)
        wsprintfA(owner, "unknown (the value is now %u)", replaced.now);
    else if (replaced.now && !ModuleNameAt(replaced.now, owner, sizeof(owner)))
        wsprintfA(owner, "code at 0x%08X, outside any DLL", replaced.now);
    if (!replaced.essential) {
        Log("Another plugin changed the %s at 0x%08X (now %s); if it does not call on to this plugin, that part is "
            "lost\n",
            replaced.name, replaced.at, owner);
        return;
    }
    TurnOff();
    static char text[1024];
    wsprintfA(text,
              "Another plugin replaced Single Pass Lighting's %s, which it needs. The game uses its stock lighting."
              "\n\nReplaced by: %s",
              replaced.name, owner);
    Log("%s (at 0x%08X)\n", text, replaced.at);
    if (!gPendingMessage)
        gPendingMessage = text;
}

// New Vegas Reloaded and its forks (Vegas Shaders, NVGX, ...) replace ShadowLightShader's shaders with their own
// lighting; geometry moved to Lighting30 would lose it. They all build those shaders from a template named
// ObjectTemplate, so any loaded plugin holding that name counts, whatever the fork is called. Checked once every
// plugin has loaded, since one may load after this one; geometry loads later, with the world.
// shortcut: a fork that renames its object template is missed; add its marker here if one appears.
void TurnOffForOtherRenderers() {
    char other[MAX_PATH];
    if (!FindPluginContaining("ObjectTemplate", other, sizeof(other)))
        return;
    TurnOff();
    Log("%s replaces ShadowLightShader's lighting (New Vegas Reloaded or a fork): single-pass lighting off\n", other);
}

// A required NVSE plugin, found by its DLL name: without it, single-pass lighting goes off.
// Shader Loader loads the plugin's shaders from Data\Shaders\Loose. Without it the game keeps the stock Lighting30
// shaders, which read 3 of the up to 19 lights a pass gets.
// LOD Flicker Fix is optional: the shadow receivers (SM3025-SM3028.vso) detect its reversed depth per draw
// (tools/shaders/lodfix.py).
void RequirePlugin(const char* dll, const char* message) {
    if (GetModuleHandleA(dll))
        return;
    TurnOff();
    Log("%s not loaded: single-pass lighting off\n", dll);
    if (!gPendingMessage)
        gPendingMessage = message;
}

// The plugin's shaders must be the ones Shader Loader loads (lighting/shader_files.cpp). Another mod's shader with
// the same name wins when that mod is later in the load order.
void RequireOwnShaders() {
    const char* foreign = lighting::FindForeignShader();
    if (!foreign)
        return;
    TurnOff();
    Log("Data\\Shaders\\Loose\\%s is missing or another mod's: single-pass lighting off\n", foreign);
    if (!gPendingMessage)
        gPendingMessage = "Another mod overwrites Single Pass Lighting's shaders, or they are missing. The game uses "
                          "its stock lighting. Load Single Pass Lighting after the other mod; the log names the file.";
}

void OnMessage(NVSEMessagingInterface::Message* msg) {
    if (msg->type == NVSEMessagingInterface::kMessage_DeferredInit) { // every plugin has loaded and patched by now
        RequirePlugin("Fallout Shader Loader.dll", "Single Pass Lighting requires Shader Loader, which is not "
                                                   "installed. The game uses its stock lighting.");
        RequireOwnShaders();
        TurnOffForOtherRenderers();
        CheckPatches();
    } else if (msg->type == NVSEMessagingInterface::kMessage_MainGameLoop) {
        lighting::DebugViewFrame();
        if (gPendingMessage && game::ShowMessage(gPendingMessage))
            gPendingMessage = nullptr;
    }
}

} // namespace

EXTERN_DLL_EXPORT bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info) {
    info->infoVersion = PluginInfo::kInfoVersion;
    info->name = kPluginName;
    info->version = kPluginVersion;
    return !nvse->isEditor;
}

EXTERN_DLL_EXPORT bool NVSEPlugin_Load(NVSEInterface* nvse) {
    OpenLog();
    Log("%s %u.%u.%u, runtime 0x%08X\n", kPluginName, kPluginVersion / 100, kPluginVersion / 10 % 10,
        kPluginVersion % 10, nvse->runtimeVersion);
    Log("A/B switch gOptimize at 0x%08X\n", reinterpret_cast<uintptr_t>(&gOptimize));
    InstallSinglePass();
    lighting::InitDebugView();
    auto* messaging = static_cast<NVSEMessagingInterface*>(nvse->QueryInterface(kInterface_Messaging));
    if (!messaging || !messaging->RegisterListener(nvse->GetPluginHandle(), "NVSE", OnMessage))
        Log("No NVSE messaging: patches won't be checked after other plugins load\n");
    return true;
}

BOOL WINAPI DllMain(HANDLE, DWORD, LPVOID) {
    return TRUE;
}
