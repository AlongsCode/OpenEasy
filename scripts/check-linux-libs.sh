#!/usr/bin/env bash
# Force all public support-library functions into one Linux executable.
set -euo pipefail
export LC_ALL=C
arg=$(cd "$1" && pwd)
shift
if (( $# == 0 )); then echo "missing library list" >&2; exit 2; fi
if [[ -d "$arg/sysroot/linux-x64-glibc" && -d "$arg/libs" ]]; then
    sysroot="$arg/sysroot/linux-x64-glibc"
    libs_root="$arg/libs"
elif [[ "$(basename "$(dirname "$arg")")" == "sysroot" && -d "$arg/../../libs" ]]; then
    sysroot="$arg"
    libs_root=$(cd "$arg/../../libs" && pwd)
else
    sysroot="$arg"
    libs_root=""
fi
find_archive() {
    local name=$1
    if [[ -n "$libs_root" && -f "$libs_root/$name/native/linux-x64-glibc/lib${name}_static.a" ]]; then
        printf '%s\n' "$libs_root/$name/native/linux-x64-glibc/lib${name}_static.a"
    else
        printf '%s\n' "$sysroot/lib${name}_static.a"
    fi
}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cd "$tmp"
printf 'int main(void) {return 0;}\n' | gcc -x c -c -o main.o -
roots=()
archives=()
for name in "$@"; do
    a=$(find_archive "$name")
    archives+=("$a")
    nm -g --defined-only "$a" 2>nm.log | awk -v prefix="${name,,}_" \
        '$2=="T" && index(tolower($3),prefix)==1 {print $3}' | sort -u > exports
    grep -q '_ProcessNotifyLib$' exports || { echo "Missing $name notification entry point" >&2; exit 1; }
    while read -r symbol; do roots+=(-u "$symbol"); done < exports
    echo "$name $(wc -l < exports)"
done
ert=$(find_archive "ert")
ld -dynamic-linker /lib64/ld-linux-x86-64.so.2 --gc-sections --eh-frame-hdr -L"$sysroot" \
    "${roots[@]}" -o check "$sysroot/Scrt1.o" "$sysroot/crti.o" "$sysroot/crtbeginS.o" main.o \
    --start-group "${archives[@]}" "$ert" -lgcc_s -lgcc -lgcc_eh -lpthread -ldl -lm -lrt -lc \
    --end-group "$sysroot/crtendS.o" "$sysroot/crtn.o"
ver=$(readelf --version-info check | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
echo "$# libraries: $((${#roots[@]}/2)) entry points, highest version $ver"
[[ $(printf "%s\n" "$ver" GLIBC_2.28 | sort -V | tail -1) == GLIBC_2.28 ]]
"$sysroot/ld-linux-x86-64.so.2" --library-path "$sysroot" ./check
