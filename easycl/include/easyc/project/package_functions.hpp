#pragma once

// 易包信息段（0x0D）的编译器辅助：直接使用 eobjparse::sections::PackageInfo，
// 仅保留模块合并后的宿主子程序槽位重映射函数。

#include "eobjparse/sections/package_info.hpp"

namespace easyc::program { struct ProgramModel; }

namespace easyc::project {

void RemapHostPackageNames(eobjparse::sections::PackageInfo& packages,
                           const program::ProgramModel& host,
                           const program::ProgramModel& merged);

}  // namespace easyc::project
