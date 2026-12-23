// GCC 13 normally initializes iostreams inside libstdc++ itself. The packaged
// GCC 10 runtime expects the translation units to initialize them instead.
#include <bits/c++config.h>
#undef _GLIBCXX_USE_INIT_PRIORITY_ATTRIBUTE
#define _GLIBCXX_USE_INIT_PRIORITY_ATTRIBUTE 0
