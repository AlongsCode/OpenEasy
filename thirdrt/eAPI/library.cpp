// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI eapi_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "F7FC1AE45C5C4758AF03EF19F18A395D",
    .m_nMajorVersion = 3,
    .m_nMinorVersion = 1,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "应用接口支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库封装了常用的Windows API功能。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 11,
    .m_nCategoryCount = 4,
    .m_szzCategory = "0000系统处理\0" "0000网络通信\0" "0000窗口操作\0" "0000杂项\0",
    .m_nCmdCount = 89,
    .m_pfnNotify = &eapi_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(eAPI, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI eapi_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_eAPI::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("eapi_ProcessNotifyLib");
    case abi::NotifyLib::GetDependentLibs:
#ifdef _WIN32
        return reinterpret_cast<abi::notify_ret_t>(
            "iphlpapi.lib\0"
            "shlwapi.lib\0"
            "mpr.lib\0"
            "winmm.lib\0"
            "ws2_32.lib\0"
            "version.lib\0"
            "winspool.lib\0"
            "comdlg32.lib\0"
            "netapi32.lib\0"
            "wininet.lib\0"
            "psapi.lib\0"
            "ole32.lib\0"
            "oleaut32.lib\0"
            "uuid.lib\0"
            "shell32.lib\0"
            "gdi32.lib\0"
            "user32.lib\0"
            "advapi32.lib\0"
            "gdiplus.lib\0"
            "setupapi.lib\0"
            "wbemuuid.lib\0"
        );
#else
        return abi::nr_err;
#endif
#endif
    default:
        return abi::nr_err;
    }
}
