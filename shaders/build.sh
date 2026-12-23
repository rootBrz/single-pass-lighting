#!/usr/bin/env bash
# Builds the 19-light Lighting30 shaders into shaders/Loose (install as Data/Shaders/Loose, loaded by Shader
# Loader; committed, since the release workflow has no game files to build them from) and checks them against the shipped ones with tools/shaders/check.py.
# Usage: shaders/build.sh <Data/Shaders/shaderpackage017.sdp> <d3dcompiler_43.dll (native, 32-bit)>
# Needs wine, i686-w64-mingw32-gcc and python3 with numpy.
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
package="$1"
compiler_dll="$2"
tools="${root}/tools/shaders"
work="${root}/build/shaders"
rm -rf "${work}"
mkdir -p "${work}/stock" "${work}/list" "${work}/stocklist" "${work}/Loose"

i686-w64-mingw32-gcc -O1 "${tools}/dis.c" -o "${work}/dis.exe"
i686-w64-mingw32-gcc -O1 "${tools}/asm.c" -o "${work}/asm.exe"
i686-w64-mingw32-gcc -O2 "${tools}/compile.c" -o "${work}/compile.exe"
cp "${compiler_dll}" "${work}/d3dcompiler_43.dll"
python3 "${tools}/extract_sdp.py" "${package}" "${work}/stock"

export WINEDEBUG=-all
# dis.exe/asm.exe run on wine's built-in d3dcompiler (its listings print full positional swizzles, which conv.py
# and emu.py read); only the HLSL compiler needs Microsoft's native one.
run() { (cd "${work}" && wine "$@" 2>/dev/null | tr -d '\r'); }

# Rebuilt with the light loop: the shaders of the main Lighting30 passes the game uses.
rebuilt=("SM3000 " "SM3001 SPECULAR" "SM3010 GLOW" "SM3011 SPECULAR GLOW")
# Converted to 3.0 as they are: they share Lighting30 passes with a rebuilt shader, and D3D9 pairs ps_3_0
# only with vs_3_0 (found from the pass table at 0x01200EDC, pass types 0x17F-0x1C7).
converted=(SM3002.pso SM3003.pso SM3004.pso SM3006.pso SM3008.pso SM3009.pso SM3037.pso
           SM3000.vso SM3002.vso SM3003.vso SM3005.vso)
# The passes drawn over the main ones: environment map (0x1BD-0x1C2) and actor shadow receivers (0x1C4-0x1C7, with
# SM3025-SM3028.vso below). In 3.0 too, so their depth matches the main pass's on every driver.
converted+=(SM3012.vso SM3013.vso SM3014.vso SM3015.vso SM3024.pso SM3025.pso SM3029.pso)

cp "${root}/shaders/lighting30.hlsl" "${work}/lighting30.hlsl"
for entry in "${rebuilt[@]}"; do
  read -r name defines <<<"${entry}"
  # shellcheck disable=SC2086
  (cd "${work}" && WINEDLLOVERRIDES=d3dcompiler_43=n wine ./compile.exe lighting30.hlsl main ps_3_0 "Loose/${name}.pso" ${defines})
  run ./dis.exe "stock/${name}.pso" >"${work}/stocklist/${name}.pso.asm"
done
# The receivers' pixel shader, with ShadowLightShader's depth bias, reading its own zero where it read pixel c8, which
# nothing sets (tools/shaders/receiver_alpha.py); check.py compares the 3.0 one with this.
python3 "${tools}/receiver_alpha.py" "${work}/stock/SM3029.pso" "${work}/SM3029.pso"
for name in "${converted[@]}"; do
  source="stock/${name}"
  [ "${name}" = SM3029.pso ] && source="${name}"
  run ./dis.exe "${source}" >"${work}/stocklist/${name}.asm"
  python3 "${tools}/conv.py" "${work}/stocklist/${name}.asm" "${work}/${name}.3.asm" --sm3
  case "${name}" in SM3024.pso | SM3025.pso) python3 "${tools}/env_map.py" "${work}/${name}.3.asm" ;; esac
  run ./asm.exe "${name}.3.asm" "Loose/${name}"
  [ -s "${work}/Loose/${name}" ] || { echo "assembling ${name} failed" >&2; exit 1; }
done
for number in 2017 2034 2051 2053 2055 2057 2058; do # the specular and reflections check.py expects
  run ./dis.exe "stock/SLS${number}.pso" >"${work}/stocklist/SLS${number}.pso.asm"
done
for number in 2050 2051; do # the vertex shaders of those reflections
  run ./dis.exe "stock/SLS${number}.vso" >"${work}/stocklist/SLS${number}.vso.asm"
done
for file in "${work}"/Loose/*; do
  run ./dis.exe "Loose/$(basename "${file}")" >"${work}/list/$(basename "${file}").asm"
done
python3 "${tools}/check.py" "${work}/stocklist" "${work}/list"

# The Lighting30 shadow receivers, with the depth flip LOD Flicker Fix makes to ShadowLightShader's applied when
# the light projection is reversed, so they work with and without it (tools/shaders/lodfix.py). After check.py,
# which compares Loose with stock unchanged.
lodfix=(SM3025.vso SM3026.vso SM3027.vso SM3028.vso)
mkdir -p "${work}/lodfixlist"
for name in "${lodfix[@]}"; do
  run ./dis.exe "stock/${name}" >"${work}/stocklist/${name}.asm"
  python3 "${tools}/lodfix.py" patch "${work}/stocklist/${name}.asm" "${work}/${name}.lodfix.asm"
  python3 "${tools}/conv.py" "${work}/${name}.lodfix.asm" "${work}/${name}.3.asm" --sm3
  run ./asm.exe "${name}.3.asm" "Loose/${name}"
  [ -s "${work}/Loose/${name}" ] || { echo "assembling ${name} failed" >&2; exit 1; }
  run ./dis.exe "Loose/${name}" >"${work}/lodfixlist/${name}.asm"
done
python3 "${tools}/lodfix.py" check "${work}/stocklist" "${work}/lodfixlist"
# The debug view's pixel shader (src/lighting/debug_view.cpp): embedded in the DLL, not installed in Loose.
cp "${root}/shaders/debug_view.hlsl" "${work}/debug_view.hlsl"
(cd "${work}" && WINEDLLOVERRIDES=d3dcompiler_43=n wine ./compile.exe debug_view.hlsl main ps_3_0 debug_view.pso)
cp "${work}/debug_view.pso" "${root}/shaders/debug_view.pso"
# Marks every shader as this plugin's, so it can tell when another mod's replaces one (tools/shaders/mark.py).
python3 "${tools}/mark.py" "${work}"/Loose/*
python3 "${tools}/limits.py" "${work}"/Loose/*
rm -rf "${root}/shaders/Loose"
cp -r "${work}/Loose" "${root}/shaders/Loose"
echo "built: ${root}/shaders/Loose"
