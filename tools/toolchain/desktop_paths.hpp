#pragma once

// Windows 宿主。EasyCL（编译器/doctor）与 easy_toolchain（工具链管理器）共用同一套
// Clang / LLD / MSVC / Windows SDK / Git 探测逻辑，保证自检与实际编译链接的查找顺序一致。
#include "desktop_env.hpp"
#include "desktop_msvc.hpp"
#include "desktop_llvm.hpp"
