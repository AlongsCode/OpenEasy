#!/usr/bin/env bash
# Cross-link inputs for EasyCL. Build with Ubuntu 24.04 GCC 13 and the glibc 2.28 sysroot.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-"$root/thirdrt/algui/out/linux-x64-glibc"}
if [[ -n "${2:-}" ]]; then
    lib=$2
elif [[ -d "$root/bin/sysroot/linux-x64-glibc" ]]; then
    lib="$root/bin/sysroot/linux-x64-glibc"
else
    lib="$root/bin/static_lib/linux-x64-glibc"
fi
skia=${ALGUI_SKIA_ROOT:-"$root/ide_algui/algui/third_party/skia"}
test -f "$skia/lib/libskia.a" || { echo 'Set ALGUI_SKIA_ROOT to the Linux Skia SDK' >&2; exit 1; }
test -f "$lib/Scrt1.o"
mkdir -p "$out"
out=$(realpath "$out")
lib=$(realpath "$lib")
work=${EASY_ALGUI_BUILD_DIR:-"$out/build"}
source "$root/scripts/linux-gui-sysroot.sh"
cmake -S "$root/thirdrt/algui" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DALGUI_BUILD_SHARED=OFF -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" -DALGUI_SKIA_ROOT="$skia" \
    -DCMAKE_C_FLAGS="$cflags" -DCMAKE_CXX_FLAGS="$cxxflags -include \"$work/glibc228.h\"" \
    -DCMAKE_EXE_LINKER_FLAGS="$link -Wl,--allow-shlib-undefined" -DCMAKE_SHARED_LINKER_FLAGS="$link -Wl,-z,defs"
cmake --build "$work" --target algui_static algui_fne --parallel "${JOBS:-4}"
ver=$(readelf -V "$work/libalgui_fne.so" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
echo "AlGUI binding requires $ver"
[[ $(printf '%s\n' "$ver" GLIBC_2.28 | sort -V | tail -1) == GLIBC_2.28 ]]
ldd -r "$work/libalgui_fne.so" > "$work/linked.txt" 2>&1
if grep -E 'not found|undefined symbol' "$work/linked.txt"; then exit 1; fi

# Use the same GCC 10 base as build-linux-cxx.sh. GCC 13 headers also use
# __throw_bad_array_new_length and basic_string::_M_replace_cold. Taking only
# those two objects avoids pulling glibc 2.32+ into the rest of the C++ runtime.
cache=${EASY_GLIBC_CXX_CACHE:-"$root/thirdrt/DeelxRegEx/out/linux-x64-glibc"}
mkdir -p "$cache"
pkg="$cache/libstdc++-10-dev.deb"
if [[ ! -s "$pkg" ]]; then
    curl -fsSL --retry 3 -o "$pkg.part" \
        "https://deb.debian.org/debian/pool/main/g/gcc-10/libstdc++-10-dev_10.2.1-6_amd64.deb"
    mv "$pkg.part" "$pkg"
fi
echo "20b1f56863dcc5f187d6cb53b2aa6149bd013be4ec67e10c2c31a22fda619a01  $pkg" | sha256sum -c -
dpkg-deb -x "$pkg" "$work/gcc10"
cp "$work/gcc10/usr/lib/gcc/x86_64-linux-gnu/10/libstdc++.a" "$out/"
(
    cd "$work"
    ar x "$(g++ -print-file-name=libstdc++.a)" functexcept.o string-inst.o
    ar rcs "$out/libstdc++.a" functexcept.o string-inst.o
    # MRI takes each input separately. Use local names even if SDK paths contain spaces.
    for component in skia skparagraph skshaper skunicode_core skunicode_icu; do
        ln -sfn "$skia/lib/lib$component.a" "lib$component.a"
    done
    {
        echo 'create combined.a'
        for archive in libalgui_static.a along/libalgui{,_svg,_lexbor,_yyjson}.a \
            lib{skia,skparagraph,skshaper,skunicode_core,skunicode_icu}.a; do
            echo "addlib $archive"
        done
        echo save
        echo end
    } | ar -M
    cp combined.a "$out/libalgui_static.a"
)
# Link-time inputs only. The installed desktop provides its own SONAMEs.
for name in X11 xcb fontconfig freetype; do
    cp -L "/usr/lib/$machine/lib$name.so" "$out/"
done
