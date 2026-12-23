// library.cpp — 整个库唯一的入口声明文件。
// 以后任何成员新增/删改 cmds/*.cpp、types/*.cpp、consts/*.cpp 都完全不需要碰这个文件！
#include "common.hpp"

inline constexpr auto kCategories = edk::categories("数学运算", "文本工具");

inline constexpr edk::library_meta kLibMeta = {
    .name      = "模块化现代示例库",
    .guid      = "{A74C91E2-8B10-4E33-9C4D-2026MODLIB01}",
    .explain   = "类 elibstl 一文件一命令风格：新增 .cpp 直接丢进去编译，链接段自动收集，索引永久稳定且防撞号。",
    .language  = edk::lang::utf8,
    .major_ver = 1,
    .minor_ver = 0,
    .build_num = 1,
    .author    = "OpenEasyCore",
};

EDK_AUTO_LIBRARY(modlib, kLibMeta, kCategories, nullptr)
