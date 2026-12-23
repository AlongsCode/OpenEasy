// 机器识图支持库 EDK v2 入口（仅 Windows）
#include "common.hpp"

inline constexpr auto kCategories = edk::categories("机器识图");

inline constexpr edk::platform::platform_support_table kMvPlatformTable =
    edk::platform::make_table(
        edk::platform::ExtOs::Windows,
        edk::platform::ExtOs::Windows,
        edk::platform::ExtOs::Windows);

static edk::abi::notify_ret_t EDK_WINAPI mv_user_notify(
    edk::abi::NotifyLib nMsg, edk::abi::notify_param_t /*p1*/, edk::abi::notify_param_t /*p2*/) {
    if (nMsg == edk::abi::NotifyLib::NasGetPlatformTable) {
        return reinterpret_cast<edk::abi::notify_ret_t>(&kMvPlatformTable);
    }
    return edk::abi::nr_err;
}

inline constexpr edk::library_meta kLibMeta = {
    .name        = "机器识图支持库",
    .guid        = "a4c9e71b30f248d59e612026mvisionw",
    .explain     = "Windows 机器视觉与识图支持库，提供“机器识图”（中文方法）、“MachineVision”（英文方法）和“模型识图”三个类，"
                   "包含截屏、找色、找图、点阵字库 OCR、键鼠模拟、窗口与叠加层管理及只读内存检索等功能。",
    .language    = edk::lang::utf8,
    .major_ver   = 2,
    .minor_ver   = 0,
    .build_num   = 202601,
    .os          = edk::abi::os_win,
    .flags       = edk::abi::lbs_none,
    .author      = "OpenEasy contributors",
    .email       = "",
    .homepage    = "",
    .other       = "",
    .depend_libs = "user32.lib\0gdi32.lib\0gdiplus.lib\0bcrypt.lib\0shell32.lib\0imm32.lib\0comdlg32.lib\0winmm.lib\0advapi32.lib\0ole32.lib\0iphlpapi.lib\0winhttp.lib\0psapi.lib\0\0",
};

EDK_AUTO_LIBRARY(mvision, kLibMeta, kCategories, &mv_user_notify)
