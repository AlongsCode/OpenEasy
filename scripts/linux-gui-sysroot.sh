# Sourced by Linux IDE and AlGUI builds after resolving root, lib and work.
mkdir -p "$work"
cat > "$work/glibc228.h.new" <<'EOF'
#include <bits/c++config.h>
#undef _GLIBCXX_USE_PTHREAD_COND_CLOCKWAIT
#undef _GLIBCXX_USE_PTHREAD_MUTEX_CLOCKLOCK
#undef _GLIBCXX_USE_PTHREAD_RWLOCK_CLOCKLOCK
#undef _GLIBCXX_HAVE_ARC4RANDOM
EOF
if ! cmp -s "$work/glibc228.h.new" "$work/glibc228.h"; then
    cp "$work/glibc228.h.new" "$work/glibc228.h"
fi
# Use 2.28 headers as well as the link libraries. Host glibc headers in GCC 13
# would emit __isoc23_* and __libc_single_threaded references. Expose only the
# native display SDKs, not the host's /usr/include tree.
sys="$root/tools/linux-x64-glibc-sysroot/usr/include"
test -f "$sys/features.h"
mkdir -p "$work/native"
for sdk in X11 xcb fontconfig freetype2; do
    ln -sfn "/usr/include/$sdk" "$work/native/$sdk"
done
gccver=$(g++ -dumpversion)
machine=$(g++ -dumpmachine)
cflags="-nostdinc -isystem $(gcc -print-file-name=include) -isystem \"$sys/$machine\" -isystem \"$sys\" -isystem \"$work/native\""
cxxflags="-isystem /usr/include/c++/$gccver -isystem /usr/include/$machine/c++/$gccver -isystem /usr/include/c++/$gccver/backward $cflags"
link="-B\"$lib/\" -L\"$lib\" -Wl,--no-as-needed -lpthread -ldl -lrt -lm -Wl,--as-needed"
