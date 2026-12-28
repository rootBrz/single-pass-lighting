# Single Pass Lighting

NVSE plugin for Fallout: New Vegas that raises the frame rate in places with many lights, like casinos and other lit
interiors.

| Location | Renderer | Before | After | Gain |
|---|---|---|---|---|
| Atomic Wrangler | Direct3D 9 | 80 (68) | 119 (101) | +48% |
| Atomic Wrangler | DXVK | 131 (107) | 169 (139) | +29% |
| The Thorn | Direct3D 9 | 62 (53) | 128 (107) | +107% |
| The Thorn | DXVK | 97 (85) | 177 (142) | +82% |

Average FPS, 1% lows in brackets.

## How it works

The game draws lit objects several times: once for every three lights, plus extra passes for ambient light and
highlights. In a busy interior that adds up to thousands of draws per frame, and the CPU can't keep up. This plugin
makes the game draw each object once with all its lights, using a shader the engine already had.

Distant land, transparent objects and graphics cards without Shader Model 3.0 still use the original lighting.

## Install

You need game version 1.4.0.525, [xNVSE](https://github.com/xNVSE/NVSE) and
[Shader Loader](https://www.nexusmods.com/newvegas/mods/87814). Install the archive from [Releases](../../releases) with
a mod manager or unpack it into `Data`.

## Compatibility

- **LOD Flicker Fix:** works, but load this mod after it.
- **New Vegas Reloaded**, [Vegas Shaders](https://www.nexusmods.com/newvegas/mods/100538) and
  [NVGX](https://github.com/Jyggalag999/NVGX) don't work with this mod. It turns itself off if you have one of them.
- **Other shader mods:** if one replaces a shader this mod needs, the mod turns itself off. Leftover shaders from
  another version of this mod do the same.

When the mod turns itself off, a message box tells you why (with New Vegas Reloaded and its forks it's only in the log).
If another plugin is the cause, the message names it when it can. The log is `logs/SinglePassLighting.log`. Please
include it in bug reports.

Building and the debug view are covered in [DEVELOPMENT.md](DEVELOPMENT.md).

## Credits

- [WallSoGB](https://github.com/WallSoGB) for [Shader Loader](https://github.com/WallSoGB/Fallout-Shader-Loader) and
  SafeWrite, taken from [Fallout-Real-Time-Menus](https://github.com/WallSoGB/Fallout-Real-Time-Menus)
- Pr0bability and WallSoGB for [LOD Flicker Fix](https://github.com/pr0bability/fnv-lod-flicker-fix), whose depth fix is
  used in the shadow shaders
- [xNVSE](https://github.com/xNVSE/NVSE) team

GPL-3.0. The shaders in `shaders/Loose` are made from the game's own shaders (Bethesda Softworks) and aren't covered by
it.
