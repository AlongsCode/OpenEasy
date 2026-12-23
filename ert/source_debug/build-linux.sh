#!/usr/bin/env bash
# Build once for the distribution. User projects link this archive only on F5.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:-"$root/ert/out/ert/linux-x64-glibc"}
sys=${2:-"$root/tools/linux-x64-glibc-sysroot"}
mkdir -p "$out"
work=$(mktemp -d "$out/.debug.XXXXXXXX")
trap 'rm -f "$work/runtime.o" "$work/runtime.a"; rmdir "$work"' EXIT
g++ --sysroot="$sys" -isystem "$sys/usr/include/x86_64-linux-gnu" \
    -I"$root/scripts/glibc-cxx" -I"$root/edk/include/edk" \
    -std=c++17 -O2 -fPIC -ffunction-sections -fdata-sections -fno-gnu-unique \
    -Wall -Wextra -pthread -c "$root/ert/source_debug/runtime.cpp" -o "$work/runtime.o"
ar rcs "$work/runtime.a" "$work/runtime.o"
mv -f "$work/runtime.a" "$out/libeasy_source_debug.a"
