// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI btdownload_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "32F502732D7A44809082F855618D6BD4",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 3,
    .m_nRqSysMinorVer = 7,
    .m_nRqSysKrnlLibMajorVer = 3,
    .m_nRqSysKrnlLibMinorVer = 7,
    .m_szName = "BT下载支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库提供BT下载功能。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "OpenEasy",
    .m_szOther = "BitTorrent engine: libtorrent-rasterbar",
    .m_nDataTypeCount = 8,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000全局命令\0",
    .m_nCmdCount = 28,
    .m_pfnNotify = &btdownload_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(btdownload, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI btdownload_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_btdownload::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("btdownload_ProcessNotifyLib");
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>("ws2_32.lib\0mswsock.lib\0iphlpapi.lib\0bcrypt.lib\0advapi32.lib\0crypt32.lib\0user32.lib\0");
#endif
    default:
        return abi::nr_err;
    }
}
