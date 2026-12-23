#!/usr/bin/env bash
# Ubuntu 24.04 / GCC 13. Build a glibc <= 2.28 archive linkable by easycl without a host libstdc++.so.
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

# Reuse cached signed Debian Bullseye libstdc++-10-dev package when present, otherwise fetch.
pkg=libstdc++-10-dev.deb
cached="$base/thirdrt/DeelxRegEx/out/linux-x64-glibc/$pkg"
if [[ ! -s "$pkg" && -s "$cached" ]]; then
    cp "$cached" "$pkg"
fi
if [[ ! -s "$pkg" ]]; then
    curl -fsSL --retry 3 -o "$pkg.part" \
        "https://deb.debian.org/debian/pool/main/g/gcc-10/libstdc++-10-dev_10.2.1-6_amd64.deb"
    mv "$pkg.part" "$pkg"
fi
echo "20b1f56863dcc5f187d6cb53b2aa6149bd013be4ec67e10c2c31a22fda619a01  $pkg" | sha256sum -c -
if [[ ! -s gcc10/usr/lib/gcc/x86_64-linux-gnu/10/libstdc++.a ]]; then
    dpkg-deb -x "$pkg" gcc10
fi

cmake -S "$src" -B glibc -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_SYSROOT="$sys" \
    -DCMAKE_C_FLAGS="-isystem $sys/usr/include/x86_64-linux-gnu -ffunction-sections -fdata-sections -fPIC" \
    -DCMAKE_CXX_FLAGS="-isystem $sys/usr/include/x86_64-linux-gnu -ffunction-sections -fdata-sections -fPIC -fno-gnu-unique"
cmake --build glibc --target edk_static -j "${JOBS:-5}"

nm -g --defined-only glibc/iconv_static.a | awk '$2 == "T" && $3 ~ /^iconv_(ProcessNotifyLib|fn_Global_iconv.*)$/ {print $3}' > exports
[[ $(wc -l < exports) -eq 5 ]]

# Pull in the GCC 13 exception helpers, then resolve other C++ runtime symbols with GCC 10.
ar p "$(g++ -print-file-name=libstdc++.a)" functexcept.o > glibc/functexcept.o
roots=()
while read -r sym; do roots+=(-u "$sym"); done < exports
ld -r --force-group-allocation --gc-sections "${roots[@]}" -o glibc/all.o \
   --whole-archive glibc/iconv_static.a --no-whole-archive glibc/functexcept.o \
   gcc10/usr/lib/gcc/x86_64-linux-gnu/10/libstdc++.a
# Demote STB_GNU_UNIQUE from prebuilt libstdc++.a to STB_WEAK so objcopy localizes them cleanly.
gcc -O2 -x c - -o glibc/demote_unique <<'EOF'
#include <elf.h>
#include <stdio.h>
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    FILE* f = fopen(argv[1], "r+b");
    if (!f) return 2;
    Elf64_Ehdr eh;
    if (fread(&eh, sizeof(eh), 1, f) != 1) return 3;
    for (int i = 0; i < eh.e_shnum; ++i) {
        Elf64_Shdr sh;
        fseek(f, (long)(eh.e_shoff + (Elf64_Off)i * eh.e_shentsize), SEEK_SET);
        if (fread(&sh, sizeof(sh), 1, f) != 1) return 4;
        if (sh.sh_type == SHT_SYMTAB) {
            size_t n = sh.sh_size / sh.sh_entsize;
            for (size_t j = 0; j < n; ++j) {
                Elf64_Sym sym;
                long pos = (long)(sh.sh_offset + j * sh.sh_entsize);
                fseek(f, pos, SEEK_SET);
                if (fread(&sym, sizeof(sym), 1, f) != 1) return 5;
                if (ELF64_ST_BIND(sym.st_info) == STB_GNU_UNIQUE) {
                    sym.st_info = ELF64_ST_INFO(STB_WEAK, ELF64_ST_TYPE(sym.st_info));
                    fseek(f, pos, SEEK_SET);
                    if (fwrite(&sym, sizeof(sym), 1, f) != 1) return 6;
                }
            }
        }
    }
    fclose(f);
    return 0;
}
EOF
./glibc/demote_unique glibc/all.o
objcopy --keep-global-symbols=exports glibc/all.o glibc/isolated.o
[[ $(readelf -Ws glibc/isolated.o | awk '$5 ~ /UNIQUE|GLOBAL|WEAK/ && $7 != "UND"' | wc -l) -eq 5 ]]
archive=libiconv_static.a
ar rcs "$archive.tmp" glibc/isolated.o
mv "$archive.tmp" "$archive"

sha256sum "$archive"
