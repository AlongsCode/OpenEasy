#!/usr/bin/env bash
# Linux x86_64, GCC 13, Skia m153, X11 and fontconfig development packages.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-"$root/ide_algui/out/linux-x64-glibc"}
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
if [[ -n "${EASY_IDE_ERT_STATIC:-}" ]]; then
    ert=$EASY_IDE_ERT_STATIC
elif [[ -f "$lib/../../libs/ert/native/linux-x64-glibc/libert_static.a" ]]; then
    ert="$lib/../../libs/ert/native/linux-x64-glibc/libert_static.a"
elif [[ -f "$root/bin/libs/ert/native/linux-x64-glibc/libert_static.a" ]]; then
    ert="$root/bin/libs/ert/native/linux-x64-glibc/libert_static.a"
else
    ert="$lib/libert_static.a"
fi
ert=$(realpath "$ert")
test -f "$ert"
mkdir -p "$out"
out=$(realpath "$out")
lib=$(realpath "$lib")
# Use the packaged start files and linker scripts. GCC 13 otherwise selects
# pthread_cond_clockwait from its host configuration (added in glibc 2.30).
work=${EASY_IDE_BUILD_DIR:-"$out/build"}
source "$root/scripts/linux-gui-sysroot.sh"
# The application kit also ships a GCC 10 archive for static EasyCL links.
# The IDE uses the shared C++ runtime matching the compiler of its headers.
if [[ -f "$lib/libstdc++.a" ]]; then
    cxx_runtime=$(g++ -print-file-name=libstdc++.so)
    test -f "$cxx_runtime"
    ln -sfn "$cxx_runtime" "$work/native/libstdc++.so"
    link="-L\"$work/native\" $link"
fi
# Host display libraries bring their own newer transitive dependencies. Resolve
# every symbol in our own objects at link time, then verify the host closure below.
cmake -S "$root/ide_algui" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
    -DEASY_IDE_ERT_STATIC="$ert" -DALGUI_SKIA_ROOT="$skia" -DALGUI_BUILD_SHARED=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_C_FLAGS="$cflags" -DCMAKE_CXX_FLAGS="$cxxflags -include \"$work/glibc228.h\"" \
    -DCMAKE_EXE_LINKER_FLAGS="$link -Wl,--allow-shlib-undefined" -DCMAKE_SHARED_LINKER_FLAGS="$link -Wl,-z,defs"
cmake --build "$work" --target easy_ide_algui --parallel "${JOBS:-4}"
for binary in "$work/EasyLens" "$work/algui/libalgui.so"; do
    ver=$(readelf -V "$binary" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
    echo "$binary requires $ver"
    [[ $(printf '%s\n' "$ver" GLIBC_2.28 | sort -V | tail -1) == GLIBC_2.28 ]]
done
LD_LIBRARY_PATH="$work/algui" ldd -r "$work/EasyLens" > "$work/linked.txt" 2>&1
if grep -E 'not found|undefined symbol' "$work/linked.txt"; then exit 1; fi
install -m 755 "$work/EasyLens" "$work/algui/libalgui.so" "$out/"
