#pragma once

// 易模块合并分析与重映射阶段共享的内部辅助声明。
// 仅限 easycl/src/project/module_merge*.cpp 包含。

#include <cstdio>
#include <map>
#include <string>

#include "easyc/project/module_merge.hpp"

namespace easyc::project::detail {

inline std::string HexModuleId(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

// 在模块的类继承链上查找 (类, 名字) 对应的方法（原版 ModuleFindMethod，module_import.cpp:1179-1200）。
const program::Handler* FindModuleMethod(
    const program::ProgramModel& model,
    const std::map<u32, const program::Assembly*>& assemblies,
    u32 owner,
    const std::string& name,
    bool& ambiguous,
    int depth = 0);

}  // namespace easyc::project::detail
