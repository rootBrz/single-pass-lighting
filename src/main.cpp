// Single Pass Lighting - single-pass lighting for Fallout: New Vegas 1.4.0.525.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only
//
// main.cpp   NVSE entry points and start-up
// support/   log and settings
// game/      the engine: addresses, data layouts, calls, hooks
// lighting/  the plugin's changes, built on game/ (see README.md):
//   single_pass  lit geometry loads on Lighting30 (one pass with all its lights) instead of ShadowLightShader
//   pass_lights  pass light sets are kept current (lightwatch.hpp), over-full passes keep their strongest lights
//                (lightorder.hpp), each shadow pass gets its own shadow light (shadowlights.hpp)
//   sort_skip    the engine's O(n^2) light list sort is skipped when every light fits a pass
//   light_cap    a Lighting30 pass holds up to 20 lights instead of 5
//   switch       gOptimize, the A/B switch

#include "game/addresses.hpp"
#include "game/interface.hpp"
#include "game/shaders.hpp"
#include "lighting/light_cap.hpp"
#include "lighting/pass_lights.hpp"
#include "lighting/shader_files.hpp"
#include "lighting/single_pass.hpp"
#include "lighting/sort_skip.hpp"
#include "lighting/switch.hpp"
#include "nvse/PluginAPI.h"
#include "support/log.hpp"
#include "support/modules.hpp"
#include "support/settings.hpp"


namespace {

constexpr char kPluginName[] = "Single Pass Lighting";
constexpr uint32_t kPluginVersion = SPL_VERSION; // major * 100 + minor * 10 + patch, from VERSION (build.sh)

// Shown in the game's message menu once the interface exists (the main menu).
const char* gPendingMessage = nullptr;

// All or nothing: converted geometry needs the pass light upkeep and the light cap, so a patch another plugin took
// first turns single-pass lighting off (gOptimize = 0 leaves every installed hook passing straight to stock).
// ClarifyShader goes last, since only it converts geometry. The sort skip is a speed-up only.
void InstallSinglePass() {
    if (!GetSettings().singlePass) {
        Log("Single-pass lighting off (bSinglePass=0)\n");
        return;
    }
    if (lighting::InstallPassLights() && lighting::InstallLightCap() && lighting::InstallSinglePass()) {
        lighting::InstallSortSkip();
        return;
    }
    gOptimize = 0;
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
    gOptimize = 0;
    static char text[1024];
    wsprintfA(text,
              "Another plugin replaced Single Pass Lighting's %s, which it needs. The game uses its stock lighting."
              "\n\nReplaced by: %s",
              replaced.name, owner);
    Log("%s (at 0x%08X)\n", text, replaced.at);
    if (GetSettings().singlePass && !gPendingMessage)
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
    gOptimize = 0;
    Log("%s replaces ShadowLightShader's lighting (New Vegas Reloaded or a fork): single-pass lighting off\n", other);
}

// A required NVSE plugin, found by its DLL name: without it, single-pass lighting goes off.
// - Shader Loader loads the plugin's shaders from Data\Shaders\Loose. Without it the game keeps the stock Lighting30
//   shaders, which read 3 of the up to 19 lights a pass gets.
// - LOD Flicker Fix reverses the depth range. The converted surfaces' shadow receivers (SM3025-SM3028.vso) carry the
//   depth flip it makes to ShadowLightShader's; without it every actor shadow falls on the side facing the light.
void RequirePlugin(const char* dll, const char* message) {
    if (GetModuleHandleA(dll))
        return;
    gOptimize = 0;
    Log("%s not loaded: single-pass lighting off\n", dll);
    if (GetSettings().singlePass && !gPendingMessage) // bSinglePass=0 asked for stock lighting: nothing to warn about
        gPendingMessage = message;
}

// The plugin's shaders must be the ones Shader Loader loads (lighting/shader_files.cpp). Another mod's shader with
// the same name wins when that mod is later in the load order.
void RequireOwnShaders() {
    const char* foreign = lighting::FindForeignShader();
    if (!foreign)
        return;
    gOptimize = 0;
    Log("Data\\Shaders\\Loose\\%s is missing or another mod's: single-pass lighting off\n", foreign);
    if (GetSettings().singlePass && !gPendingMessage)
        gPendingMessage = "Another mod overwrites Single Pass Lighting's shaders, or they are missing. The game uses "
                          "its stock lighting. Load Single Pass Lighting after the other mod; the log names the file.";
}

void OnMessage(NVSEMessagingInterface::Message* msg) {
    if (msg->type == NVSEMessagingInterface::kMessage_DeferredInit) { // every plugin has loaded and patched by now
        RequirePlugin("Fallout Shader Loader.dll", "Single Pass Lighting requires Shader Loader, which is not "
                                                   "installed. The game uses its stock lighting.");
        RequirePlugin("LODFlickerFix.dll", "Single Pass Lighting requires LOD Flicker Fix, which is not installed. "
                                           "The game uses its stock lighting.");
        RequireOwnShaders();
        TurnOffForOtherRenderers();
        CheckPatches();
    } else if (msg->type == NVSEMessagingInterface::kMessage_MainGameLoop && gPendingMessage) {
        if (game::ShowMessage(gPendingMessage))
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
    LoadSettings();
    InstallSinglePass();
    auto* messaging = static_cast<NVSEMessagingInterface*>(nvse->QueryInterface(kInterface_Messaging));
    if (!messaging || !messaging->RegisterListener(nvse->GetPluginHandle(), "NVSE", OnMessage))
        Log("No NVSE messaging: patches won't be checked after other plugins load\n");
    return true;
}

BOOL WINAPI DllMain(HANDLE, DWORD, LPVOID) {
    return TRUE;
}
