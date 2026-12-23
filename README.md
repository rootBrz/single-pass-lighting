# Single Pass Lighting

NVSE plugin for Fallout: New Vegas 1.4.0.525 that raises the frame rate where many lights meet, such as lit
interiors.

## Performance

Average FPS, with 1% low FPS in brackets:

| Location | Renderer | Mod off | Mod on | Average gain |
|---|---|---|---|---|
| Atomic Wrangler | Direct3D 9 | 80.2 (68.1) | 118.7 (101.2) | +48% |
| Atomic Wrangler | DXVK | 131.1 (107.0) | 169.1 (138.9) | +29% |
| The Thorn | Direct3D 9 | 61.7 (52.9) | 127.7 (107.0) | +107% |
| The Thorn | DXVK | 97.0 (85.2) | 176.6 (142.4) | +82% |

## How it works

Vanilla draws most lit geometry with `ShadowLightShader`, which needs a pass for every three lights plus separate
ambient and specular passes. A lit interior can draw thousands of passes per frame, and the main thread spends its
time submitting them. The plugin loads that geometry on the engine's own `Lighting30Shader` instead, which draws
one pass with every light.

Distant terrain and object LOD, alpha-blended geometry and GPUs without Shader Model 3.0 keep vanilla shaders.

## Install

Requires [Shader Loader](https://www.nexusmods.com/newvegas/mods/87814). Works with or without
[LOD Flicker Fix](https://www.nexusmods.com/newvegas/mods/91705).

Install the archive from [Releases](../../releases) with a mod manager, or extract it into `Data/`.

## Compatibility

- **Required:** Shader Loader.
- **LOD Flicker Fix:** optional. With it, load this mod after LOD Flicker Fix: both ship `SM30xx` shaders.
- **Not compatible:** New Vegas Reloaded and its forks, such as
  [Vegas Shaders](https://www.nexusmods.com/newvegas/mods/100538) and [NVGX](https://github.com/Jyggalag999/NVGX).
  They relight `ShadowLightShader`, which this plugin moves geometry off. The plugin detects them and turns itself
  off.
- **Other shader mods:** a mod that replaces one of this mod's shaders turns single-pass lighting off. So do shaders
  left over from another version of this mod.
- **Graphics drivers:** if the driver rejects one of this mod's shaders, single-pass lighting turns off.
- **Other NVSE plugins:** if another plugin changes code this one needs, single-pass lighting turns off, and the
  message names that plugin's DLL when it can be found. If only a small part is lost, the mod stays on and the
  message says which part. A plugin that hooks the same code after this one and still calls this mod's hook, as
  Vanilla Plus Skin does, causes no message; the log notes it.

When single-pass lighting turns off, the plugin shows why in a message box, except for New Vegas
Reloaded and its forks, which are only logged.
`logs/SinglePassLighting.log` lists every patch and check, the graphics card, whether DXVK is in use, and
the resolution, MSAA, HDR and shader package.

## Debug view

For tracking down wrongly lit surfaces, in a debug build only (`./build.sh debug`). Create an empty file
`Data/NVSE/Plugins/SinglePassLighting.debug` (with a mod manager, put it in this mod's `NVSE/plugins` folder) and
start the game:

- **F10** cycles what geometry drawn by single-pass lighting shows: a colour per render pass, a colour per object,
  its base texture, its normal map, its vertex colour, its ambient light, its lighting without textures, its fog
  amount, then off.
  Other geometry draws as usual. The mode shows in the corner.
- **F8** switches what is on screen between single-pass and stock lighting, without a reload.
- **F11** writes every draw of the next frame to `logs/SinglePassLighting.log`: for single-pass lighting draws
  the pass, the object's name and distance, the shader constants, textures and alpha state.
- **F4** turns the register audit on and off: while on, every draw logs the constant registers its shaders read
  that were never set or were last set for another pass.

Delete the file to turn it off.

## Build

- `./build.sh` builds `build/SinglePassLighting.dll` and its `.pdb` (for crash logs) with clang, lld and a MinGW
  sysroot, then packs them with `shaders/Loose` into `build/SinglePassLighting.7z`, ready to install (needs `7z`).
  `./build.sh debug` adds the debug view and packs `build/SinglePassLighting-debug.7z`.
- `shaders/build.sh <shaderpackage017.sdp> <32-bit d3dcompiler_43.dll>` rebuilds the shaders into
  `shaders/Loose`. It needs wine, `i686-w64-mingw32-gcc` and python3 with numpy. The scripts in
  `tools/shaders/` convert the stock shaders and check, in an emulator, that the output matches stock.
- Both scripts stop at a shader that breaks a Direct3D 9 rule (`tools/shaders/limits.py` lists the rules and
  `tests/limits.py` tests them). DXVK and wine accept such shaders, Windows rejects them, so a shader that works
  under DXVK is not proof. Run `limits.py` after every change to shader assembly.
- `tests/*.sh` run the header-only parts of `src/` against fake game objects under wine.

Source layout: `src/game/` wraps the engine (addresses, layouts, hooks), `src/lighting/` holds the plugin's
changes and the debug view (its pixel shader is `shaders/debug_view.hlsl`), `src/support/` the log and module
lookup, and `src/main.cpp` the NVSE entry point.

## Credits

- [WallSoGB](https://github.com/WallSoGB): [Shader Loader](https://github.com/WallSoGB/Fallout-Shader-Loader),
  and `shared/SafeWrite` from [Fallout-Real-Time-Menus](https://github.com/WallSoGB/Fallout-Real-Time-Menus)
  (GPL-3.0).
- Pr0bability and WallSoGB: [LOD Flicker Fix](https://github.com/pr0bability/fnv-lod-flicker-fix), whose depth
  flip the shadow receiver shaders carry.
- The [xNVSE](https://github.com/xNVSE/NVSE) team: the plugin API in `nvse/PluginAPI.h`.

## License

GPL-3.0, see `LICENSE`. The shaders in `shaders/Loose` are built from Fallout: New Vegas's own shaders
(Bethesda Softworks) and are not covered by it.

## Release

Bump `VERSION` on `main` and add a matching `## <version>` section to `CHANGELOG.md`. The release workflow builds
the DLL, packages it with `shaders/Loose`, and publishes the GitHub release `v<version>`.
