#!/usr/bin/env bash
# Ubuntu 24.04 / GCC 13. Build an archive linkable by easycl without a host libstdc++.so.
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
base=$(cd "$src/../.." && pwd)
sys=$base/tools/linux-x64-glibc-sysroot
if [[ -n "${EASY_LINUX_LIB:-}" ]]; then
    lib=$EASY_LINUX_LIB
elif [[ -d "$base/bin/sysroot/linux-x64-glibc" ]]; then
    lib="$base/bin/sysroot/linux-x64-glibc"
else
    lib="$base/bin/static_lib/linux-x64-glibc"
fi
out=${1:-"$src/out/linux-x64-glibc"}
mkdir -p "$out"
cd "$out"
test -f "$lib/Scrt1.o"
test -d "$sys/usr/include/x86_64-linux-gnu"

# Only extract the signed-distribution package locally. No system packages are installed.
pkg=libstdc++-10-dev.deb
if [[ ! -s "$pkg" ]]; then
    curl -fsSL --retry 3 -o "$pkg.part" \
        "https://deb.debian.org/debian/pool/main/g/gcc-10/libstdc++-10-dev_10.2.1-6_amd64.deb"
    mv "$pkg.part" "$pkg"
fi
echo "20b1f56863dcc5f187d6cb53b2aa6149bd013be4ec67e10c2c31a22fda619a01  $pkg" | sha256sum -c -
dpkg-deb -x "$pkg" gcc10
cmake -S "$src" -B glibc -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_SYSROOT="$sys" \
    -DCMAKE_CXX_FLAGS="-isystem $sys/usr/include/x86_64-linux-gnu -ffunction-sections -fdata-sections -fPIC"
cmake --build glibc -j "${JOBS:-5}"
nm -g --defined-only glibc/DeelxRegEx_static.a | awk '$2 == "T" && $3 ~ /^DeelxRegEx_/ {print $3}' > exports
[[ $(wc -l < exports) -eq 45 ]]
# Pull in the GCC 13 exception helpers, then resolve other C++ runtime symbols with GCC 10.
ar p "$(g++ -print-file-name=libstdc++.a)" functexcept.o > glibc/functexcept.o
roots=()
while read -r sym; do roots+=(-u "$sym"); done < exports
ld -r --force-group-allocation --gc-sections "${roots[@]}" -o glibc/all.o \
   --whole-archive glibc/DeelxRegEx_static.a --no-whole-archive glibc/functexcept.o \
   gcc10/usr/lib/gcc/x86_64-linux-gnu/10/libstdc++.a
objcopy --keep-global-symbols=exports glibc/all.o glibc/isolated.o
archive=libDeelxRegEx_static.a
ar rcs "$archive.tmp" glibc/isolated.o
mv "$archive.tmp" "$archive"
g++ -std=c++23 -O2 -I"$src/../../edk/include" "$src/tests/verify.cpp" "$archive" -o verify
./verify
g++ --sysroot="$sys" -isystem "$sys/usr/include/x86_64-linux-gnu" -I"$src/../../edk/include" \
    -std=c++23 -O2 -c "$src/tests/glibc_basic_test.cpp" -o test.o
ld -dynamic-linker /lib64/ld-linux-x86-64.so.2 --gc-sections --eh-frame-hdr -L"$lib" \
   -o glibc_basic_test "$lib/Scrt1.o" "$lib/crti.o" "$lib/crtbeginS.o" test.o \
   --start-group "$archive" -lgcc_s -lgcc -lgcc_eh -lpthread -ldl -lm -lrt -lc \
   --end-group "$lib/crtendS.o" "$lib/crtn.o"
./glibc_basic_test
ver=$(readelf --version-info glibc_basic_test | grep -oE "GLIBC_[0-9.]+" | sort -Vu | tail -1)
echo "Target basic test: $ver"
[[ $(printf "%s\n" "$ver" GLIBC_2.28 | sort -V | tail -1) == GLIBC_2.28 ]]
sha256sum "$archive"
