# Development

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

## Release

Bump `VERSION` on `main` and add a matching `## <version>` section to `CHANGELOG.md`. The release workflow builds
the DLL, packages it with `shaders/Loose`, and publishes the GitHub release `v<version>`.
