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
#include "game/renderer.hpp"
#include "game/shaders.hpp"
#include "lighting/debug_view.hpp"
#include "lighting/light_cap.hpp"
#include "lighting/pass_lights.hpp"
#include "lighting/shader_files.hpp"
#include "lighting/single_pass.hpp"
#include "lighting/sort_skip.hpp"
#include "lighting/switch.hpp"
#include "nvse/PluginAPI.h"
#include "support/graphics.hpp"
#include "support/log.hpp"
#include "support/modules.hpp"


namespace {

constexpr char kPluginName[] = "Single Pass Lighting";
constexpr uint32_t kPluginVersion = SPL_VERSION; // major * 100 + minor * 10 + patch, from VERSION (build.sh)

// Shown in the game's message menu once the interface exists (the main menu), then cleared.
char gMessage[2048];
bool gPatchesChecked;

// Logs text and adds it to the message box; a text that no longer fits is only logged.
void Notify(const char* text) {
    Log("%s\n", text);
    if (lstrlenA(gMessage) + lstrlenA(text) + 3 > static_cast<int>(sizeof(gMessage)))
        return;
    if (*gMessage)
        lstrcatA(gMessage, "\n\n");
    lstrcatA(gMessage, text);
}

// Turns single-pass lighting off for good.
void TurnOff() {
    gOptimize = 0;
}

// What another plugin put at a patch site: its DLL's name when the site leads to one.
void DescribeOwner(const game::ReplacedPatch& site, char (&owner)[MAX_PATH]) {
    if (!site.now)
        lstrcpyA(owner, "unknown");
    else if (!ModuleNameAt(site.now, owner, sizeof(owner)))
        wsprintfA(owner, "code at 0x%08X, outside any DLL", site.now);
}

// wsprintf writes at most 1024 bytes.
void NotifyOff(const char* what, const char* name, const char* owner) {
    char text[1024];
    wsprintfA(text,
              "%s Single Pass Lighting's %s, which it needs. The game uses its stock lighting.\n\nChanged by: %s",
              what, name, owner);
    TurnOff();
    Notify(text);
}

// All or nothing: converted geometry needs the pass light upkeep and the light cap, so a patch another plugin took
// first turns single-pass lighting off, every site checked before any is written. ClarifyShader goes last, since
// only it converts geometry. The sort skip is a speed-up only.
// gOptimize = 0 stops conversion, light upkeep and the sort skip; the Lighting30 fixes stay installed (geometry
// already converted needs them) and also apply to the geometry stock draws with Lighting30.
void InstallSinglePass() {
    game::ReplacedPatch changed;
    if (game::ChangedSite(changed)) {
        char owner[MAX_PATH];
        DescribeOwner(changed, owner);
        Log("No patch made: the code at 0x%08X is not stock\n", changed.at);
        NotifyOff("Another plugin already changed", changed.name, owner);
    } else if (lighting::InstallPassLights() && lighting::InstallLightCap() && lighting::InstallSinglePass()) {
        if (!lighting::InstallSortSkip())
            Notify("Another plugin already changed Single Pass Lighting's light list sort call. The mod works, but "
                   "gains a little less speed.");
    } else {
        TurnOff();
        Notify("Single Pass Lighting could not install all its patches. The game uses its stock lighting; the log "
               "names the patch.");
    }
}

// Each patch checks its target when installed, but another plugin can still replace it while loading. Checked once, on
// the main menu's first frame: every plugin has loaded by then and no world geometry has. Losing a patch converted
// geometry needs turns single-pass lighting off; every loss is shown to the player. A detour that keeps this plugin's
// hook to call on to (as Vanilla Plus Skin's does) loses nothing and is only logged.
// shortcut: a detour that keeps the hook but never calls it is only logged too; prove the hook runs if a mod does that.
void CheckPatches() {
    game::ReplacedPatch replaced;
    while (game::FindReplacedPatch(replaced)) {
        char owner[MAX_PATH];
        DescribeOwner(replaced, owner);
        Log("The %s at 0x%08X was changed by %s\n", replaced.name, replaced.at, owner);
        if (replaced.hook && replaced.now && replaced.now != replaced.hook && RefersTo(replaced.now, replaced.hook)) {
            Log("It keeps this plugin's hook to call on to: nothing turned off\n");
        } else if (replaced.essential) {
            NotifyOff("Another plugin replaced", replaced.name, owner);
        } else {
            char text[1024];
            wsprintfA(text, "Another plugin replaced Single Pass Lighting's %s. The mod still works without that part."
                            "\n\nChanged by: %s",
                      replaced.name, owner);
            Notify(text);
        }
    }
}

// New Vegas Reloaded and its forks (Vegas Shaders, NVGX, ...) replace ShadowLightShader's shaders with their own
// lighting; geometry moved to Lighting30 would lose it. They all build those shaders from a template named
// ObjectTemplate, so any loaded plugin holding that name counts, whatever the fork is called. Checked once every
// plugin has loaded, since one may load after this one; geometry loads later, with the world.
// Only logged: the pair works, with single-pass lighting off.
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
    Notify(message);
}

// The plugin's shaders must be the ones Shader Loader loads (lighting/shader_files.cpp). Another mod's shader with
// the same name wins when that mod is later in the load order.
void RequireOwnShaders() {
    const char* foreign = lighting::FindForeignShader();
    if (!foreign)
        return;
    TurnOff();
    char text[1024];
    wsprintfA(text,
              "Single Pass Lighting's shader Data\\Shaders\\Loose\\%s is missing, from another version of the mod, "
              "or overwritten by another mod. The game uses its stock lighting. Reinstall Single Pass Lighting, or "
              "load it after the other mod.",
              foreign);
    Notify(text);
}

void LogSettings() {
    const game::GraphicsSettings now = game::ReadGraphicsSettings();
    Log("Game settings: %ux%u, MSAA %ux, transparency MSAA %s, HDR %s, bloom %s, shader package %03d\n", now.width,
        now.height, now.samples < 2 ? 0 : now.samples, now.transparencyMsaa ? "on" : "off", now.hdr ? "on" : "off",
        now.bloom ? "on" : "off", now.shaderPackage);
}

// A driver may refuse a shader, such as one with more instructions than it supports; surfaces would then draw without it.
// Before any world geometry loads, so nothing has been converted yet.
void RequireAcceptedShaders() {
    void* device = game::D3DDevice();
    if (!gOptimize || !device)
        return;
    const char* rejected = lighting::FindRejectedShader(device);
    if (!rejected)
        return;
    TurnOff();
    char text[1024];
    wsprintfA(text,
              "The graphics driver rejected Single Pass Lighting's shader %s. The game uses its stock lighting. Please "
              "report this with logs\\SinglePassLighting.log.",
              rejected);
    Notify(text);
}

void OnMessage(NVSEMessagingInterface::Message* msg) {
    switch (msg->type) {
    case NVSEMessagingInterface::kMessage_DeferredInit: // every plugin has loaded and patched by now
        RequirePlugin("Fallout Shader Loader.dll", "Single Pass Lighting requires Shader Loader, which is not "
                                                   "installed. The game uses its stock lighting.");
        RequireOwnShaders();
        TurnOffForOtherRenderers();
        break;
    case NVSEMessagingInterface::kMessage_MainGameLoop:
        if (!gPatchesChecked) { // not in DeferredInit: another plugin may patch in its own handler, after this one's
            gPatchesChecked = true;
            CheckPatches();
            if (void* device = game::D3DDevice())
                LogGraphics(device);
            LogSettings();
            RequireAcceptedShaders();
            Log("Patches checked at the main menu: single-pass lighting %s\n", gOptimize ? "on" : "off");
        }
        lighting::DebugViewFrame();
        if (*gMessage && game::ShowMessage(gMessage))
            *gMessage = 0;
        break;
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
