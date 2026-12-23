#pragma once

#include "easyc/types.hpp"

namespace easyc::projection {

// IDE、命令行和调试后端共用的原生编译选项，保留旧命令行的五个 DWORD 原值。
struct Settings {
    static constexpr u32 PreferStartupForm = 1;
    static constexpr u32 PreferStartupProcedure = 2;

    u32 entryPreference = PreferStartupForm;
    u32 dllStackCheck = 1;
    u32 noiseLevel = 0;
    u32 rawByRefPassing = 1;
    u32 skipArrayBounds = 0;

    bool operator==(const Settings&) const = default;
};

}  // namespace easyc::projection
