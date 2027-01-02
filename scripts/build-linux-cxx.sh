#!/usr/bin/env bash
set -euo pipefail
base=$(cd "$(dirname "$0")/.." && pwd)
name=$1
src=${EASY_LIB_SRC:-"$base/thirdrt/$name"}
sys="$base/tools/linux-x64-glibc-sysroot"
if [[ -n "${EASY_LINUX_LIB:-}" ]]; then
    lib=$EASY_LINUX_LIB
elif [[ -d "$base/bin/sysroot/linux-x64-glibc" ]]; then
    lib="$base/bin/sysroot/linux-x64-glibc"
else
    lib="$base/bin/static_lib/linux-x64-glibc"
fi
out=${2:-"$src/out/linux-x64-glibc"}
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$out"
test -f "$lib/Scrt1.o"
cache=${EASY_GLIBC_CXX_CACHE:-"$base/thirdrt/DeelxRegEx/out/linux-x64-glibc"}
mkdir -p "$cache"
pkg="$cache/libstdc++-10-dev.deb"
if [[ ! -s "$pkg" ]]; then
    curl -fsSL --retry 3 -o "$pkg.part" \
        "https://deb.debian.org/debian/pool/main/g/gcc-10/libstdc++-10-dev_10.2.1-6_amd64.deb"
    mv "$pkg.part" "$pkg"
fi
echo "20b1f56863dcc5f187d6cb53b2aa6149bd013be4ec67e10c2c31a22fda619a01  $pkg" | sha256sum -c -
runtime="$cache/gcc10/usr/lib/gcc/x86_64-linux-gnu/10/libstdc++.a"
if [[ ! -s "$runtime" ]]; then dpkg-deb -x "$pkg" "$cache/gcc10"; fi

flags="-isystem $sys/usr/include/x86_64-linux-gnu -ffunction-sections -fdata-sections -fPIC"
extra=()
# GCC's PCH can re-parse the EDK ABI headers in the XML engine.
if [[ $name == EXMLParser ]]; then extra+=(-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON); fi
cmake -S "$src" -B glibc -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_SYSROOT="$sys" \
    -DCMAKE_C_FLAGS="$flags -D_GNU_SOURCE" \
    -DCMAKE_CXX_FLAGS="$flags -fno-gnu-unique -I$base/scripts/glibc-cxx" "${extra[@]}"
cmake --build glibc --target edk_static -j "${JOBS:-5}"

# Retain only command and notification entry points, not vendored C symbols.
export LC_ALL=C
prefix=${name,,}
raw="glibc/${name}_static.a"
nm -g --defined-only "$raw" | awk -v p="$prefix" '$2 == "T" && index($3,p "_")==1 {print $3}' | sort -u > exports
grep -qx "${prefix}_ProcessNotifyLib" exports
# Build an exact ABI inventory from non-reserved slots.
awk -F '\t' -v p="$prefix" 'index($4,p "_")==1 && (p!="cncalendar" || $1<15) {print $4}' "$src/commands.tsv" | tr -d '\r' | sort -u > expected
echo "${prefix}_ProcessNotifyLib" >> expected
sort -u -o expected expected
diff -u expected exports

# Resolve the GCC 13 throw helpers first, then the glibc-compatible GCC 10
# runtime. Localize them so any combination of third-party archives can link.
ar p "$(g++ -print-file-name=libstdc++.a)" functexcept.o > glibc/functexcept.o
roots=()
while read -r sym; do roots+=(-u "$sym"); done < exports
ld -r --force-group-allocation --gc-sections "${roots[@]}" -o glibc/all.o \
    --whole-archive "$raw" --no-whole-archive glibc/functexcept.o --start-group "$runtime" "$(g++ -print-file-name=libstdc++.a)" --end-group
gcc -O2 "$base/scripts/glibc-cxx/localize.c" -o glibc/localize
glibc/localize glibc/all.o
objcopy --keep-global-symbols=exports glibc/all.o glibc/isolated.o
readelf -Ws glibc/isolated.o | awk '$5 ~ /UNIQUE|GLOBAL|WEAK/ && $7 != "UND" {print $8}' | sort -u > actual
diff -u exports actual
archive="lib${name}_static.a"
rm -f -- "$archive.tmp"
ar rcs "$archive.tmp" glibc/isolated.o

# Force every public entry point into an ELF, including code that a small
# example would otherwise discard. Use only the project's 2.28 runtime.
test_src="$src/tests/glibc_basic_test.cpp"
if [[ ! -f $test_src ]]; then test_src="$base/scripts/glibc-cxx/basic_test.cpp"; fi
g++ --sysroot="$sys" -isystem "$sys/usr/include/x86_64-linux-gnu" -I"$base/edk/include" \
    -I"$base/scripts/glibc-cxx" -std=c++23 -O2 -c "$test_src" -o test.o
ld -dynamic-linker /lib64/ld-linux-x86-64.so.2 --gc-sections --eh-frame-hdr -L"$lib" \
    "${roots[@]}" -o glibc_basic_test "$lib/Scrt1.o" "$lib/crti.o" "$lib/crtbeginS.o" test.o \
    --start-group "$archive.tmp" -lgcc_s -lgcc -lgcc_eh -lpthread -ldl -lm -lrt -lc \
    --end-group "$lib/crtendS.o" "$lib/crtn.o"
ver=$(readelf --version-info glibc_basic_test | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
[[ $(printf "%s\n" "$ver" GLIBC_2.28 | sort -V | tail -1) == GLIBC_2.28 ]]
"$lib/ld-linux-x86-64.so.2" --library-path "$lib" ./glibc_basic_test
echo "$name: $(wc -l < exports) exports, highest version $ver"
mv "$archive.tmp" "$archive"
