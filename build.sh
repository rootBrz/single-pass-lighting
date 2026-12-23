#!/usr/bin/env bash
set -euo pipefail
# Usage: build.sh [debug]. debug adds the debug view (src/lighting/debug_view.hpp) and names the archive -debug.

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cxx="${CXX:-clang++}"
mingw="${MINGW_ROOT:-/usr/i686-w64-mingw32}"
gxx="${MINGW_GXX:-i686-w64-mingw32-g++}"
gcc_lib="${MINGW_GCC_LIB:-$(dirname "$("${gxx}" -print-libgcc-file-name)")}"

# Ask MinGW g++ where its libstdc++ headers are: the layout differs between
# distributions (Arch, Debian/Ubuntu).
cxx_includes=()
while read -r dir; do
  cxx_includes+=(-isystem "${dir}")
done < <("${gxx}" -E -x c++ -v - </dev/null 2>&1 | sed -n 's/^ \(.*\/c++.*\)$/\1/p')

# VERSION is major.minor[.patch], one digit each after the major: NVSE gets major * 100 + minor * 10 + patch.
version="$(tr -d '[:space:]' <"${root}/VERSION")"
[[ "${version}" =~ ^([0-9]+)\.([0-9])(\.([0-9]))?$ ]] || { echo "VERSION '${version}' is not major.minor[.patch]" >&2; exit 1; }
version_number=$((BASH_REMATCH[1] * 100 + BASH_REMATCH[2] * 10 + ${BASH_REMATCH[4]:-0}))

debug_flags=()
suffix=""
if [[ "${1:-}" == debug ]]; then
  debug_flags=(-DSPL_DEBUG)
  suffix="-debug"
elif [[ $# -gt 0 ]]; then
  echo "usage: build.sh [debug]" >&2
  exit 1
fi

# Before anything is packed: a shader that breaks a Direct3D 9 rule, which DXVK and Wine would not show.
python3 "${root}/tools/shaders/limits.py" "${root}"/shaders/Loose/*

mapfile -t sources < <(find "${root}/src" -name '*.cpp' | sort)

mkdir -p "${root}/build"

"${cxx}" \
  --target=i686-w64-windows-gnu \
  --sysroot="${mingw}" \
  -std=c++20 \
  -fasm-blocks \
  -fms-extensions \
  -O2 \
  -g \
  -gcodeview \
  -DSPL_VERSION="${version_number}" \
  "${debug_flags[@]}" \
  -msse2 \
  -mfpmath=sse \
  -ffp-contract=off \
  -Wno-invalid-constexpr \
  -fno-exceptions \
  -fno-rtti \
  -nostdlib \
  -shared \
  "${cxx_includes[@]}" \
  -I"${mingw}/include" \
  -I"${root}" \
  -I"${root}/src" \
  -L"${gcc_lib}" \
  -L"${mingw}/lib" \
  -include "${root}/compat.hpp" \
  "${sources[@]}" \
  "${root}/shared/SafeWrite/SafeWrite.cpp" \
  -fuse-ld=lld \
  -Wl,--pdb="${root}/build/SinglePassLighting.pdb" \
  -Xlinker -Xlink=/pdbaltpath:%_PDB% \
  -Wl,-e,_DllMain@12 \
  -Wl,--start-group -lkernel32 -lmsvcrt -lmingwex -lgcc -luser32 -Wl,--end-group \
  -o "${root}/build/SinglePassLighting.dll"

# Install archive laid out as Data/: installs with a mod manager or by extracting into Data/.
stage="${root}/build/dist"
archive="${root}/build/SinglePassLighting${suffix}.7z"
rm -rf "${stage}" "${archive}"
mkdir -p "${stage}/NVSE/plugins" "${stage}/Shaders/Loose"
cp "${root}/build/SinglePassLighting.dll" "${root}/build/SinglePassLighting.pdb" "${stage}/NVSE/plugins/"
cp "${root}/shaders/Loose/"* "${stage}/Shaders/Loose/"
(cd "${stage}" && 7z a -bso0 "${archive}" .)
echo "built: ${archive}"
