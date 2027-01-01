#!/usr/bin/env bash
# Builds the PengVIn (native Linux) version of the mod: native-overlay/src as it is, against the Windows
# stand-ins of include/ and the layer in src/, as one shared library. Then lays out the mod's folder:
#   dist/leonida-map-tracker/{mod.toml, libleonida_map_tracker.so, fonts, LeonidaMap/{data,icons}}
# Usage: native-overlay/leonida-map-tracker/build.sh [--debug]   (CXX picks the compiler, g++ by default)
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"

# One version for both builds: mod.toml's must be the one the mod announces (update_check.h)
toml_version="$(sed -n 's/^version = "\(.*\)"/\1/p' "$here/mod.toml")"
code_version="$(sed -n 's/.*kVersion\[\] = "\(.*\)";/\1/p' "$root/native-overlay/src/update_check.h")"
if [[ -z "$toml_version" || "$toml_version" != "$code_version" ]]; then
    echo "error: mod.toml has version \"$toml_version\", update_check.h has \"$code_version\"" >&2
    exit 1
fi
out="$here/build"
dist="$here/dist/leonida-map-tracker"
cxx="${CXX:-g++}"
debug=0
[[ "${1:-}" == "--debug" ]] && debug=1
opt=(-O2 -DNDEBUG)
(( debug )) && opt=(-O0 -g)

flags=(
    -std=c++20 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden
    "${opt[@]}" -Wall -Wno-unknown-pragmas -Wno-unused-parameter -Wno-unused-function -Wno-missing-braces
    -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX
    "-ffile-prefix-map=$root/="
    -I"$here/include" -I"$here/sdk" -I"$here/third_party" -I"$here/src"
)

if "$cxx" --version | grep -q clang; then
    flags+=(-Wno-unused-private-field -Wno-nontrivial-memcall)
else
    # No GNU unique symbol, which every mod would share (PengVIn's mod SDK builds so, and pengvin-mod
    # check refuses a library with one)
    flags+=(-fno-gnu-unique -Wno-class-memaccess)
fi

read -r -a extra <<< "${CXXFLAGS:-}"
read -r -a linkextra <<< "${LDFLAGS:-}"
flags+=("${extra[@]}")

mkdir -p "$out"
objs=()
compile() {  # source, extra flags...
    local src="$1"
    shift
    local obj="$out/$(basename "${src%.cpp}").o"
    "$cxx" "${flags[@]}" "$@" -c "$src" -o "$obj"
    objs+=("$obj")
}

for src in "$root"/native-overlay/src/*.cpp; do
    # The files that read the game's memory under __try: the guard comes in first (not in the others, as it
    # takes the name __try from libstdc++)
    if grep -q '__try' "$src"; then
        compile "$src" -include lmap_seh.h
    else
        compile "$src"
    fi
done
for src in "$here"/src/*.cpp; do
    compile "$src"
done

lib="$out/libleonida_map_tracker.so"
# libstdc++'s templates are made visible by its headers: only the entry point leaves the library
printf '{ global: pengvin_mod_entry; local: *; };\n' > "$out/exports.map"
"$cxx" -shared -o "$lib" "${objs[@]}" -Wl,-z,defs -Wl,--as-needed -Wl,--version-script="$out/exports.map" "${linkextra[@]}" -ldl -lpthread
(( debug )) || { strip --strip-unneeded "$lib" 2>/dev/null || true; }

exported="$(nm -D --defined-only "$lib" | awk '$2 ~ /^[TDBVW]$/ {print $3}')"
if [[ "$exported" != "pengvin_mod_entry" ]]; then
    echo "error: the library must export only pengvin_mod_entry, it exports:" >&2
    echo "$exported" >&2
    exit 1
fi

rm -rf "$dist"
mkdir -p "$dist/LeonidaMap"
cp "$lib" "$dist/"
cp "$here/mod.toml" "$dist/"
cp -r "$root/assets/data" "$root/assets/icons" "$dist/LeonidaMap/"
cp -r "$here/fonts" "$dist/"
# The library is GPL-3.0-or-later as a whole (sdk/pengvin_mod.h): its texts go with it
mkdir -p "$dist/licenses"
cp "$root/LICENSE" "$dist/"
cp "$root/licenses/"*.txt "$dist/licenses/"
echo "Built $dist"
