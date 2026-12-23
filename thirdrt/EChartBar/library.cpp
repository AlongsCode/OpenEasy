// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI echartbar_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "9A3F84D7FDEB4a0486F2711D5104B7F7",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
#ifdef EASY_SUPPORT_ERT
    .m_nRqSysKrnlLibMajorVer = 1,
#else
    .m_nRqSysKrnlLibMajorVer = 6,
#endif
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "数据图表支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库提供了柱状图、饼形图、曲线图等控件。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大有吴涛易语言软件公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)88995831",
    .m_szFax = "+86(0411)88995834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://dywt.com.cn",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 3,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 3,
    .m_pfnNotify = &echartbar_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(EChartBar, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI echartbar_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
#ifdef EASY_SUPPORT_ERT
    case abi::NotifyLib::GetDependentLibs:
        return abi::NotifyPtr("comctl32.lib\0gdi32.lib\0");
#endif
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_EChartBar::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("echartbar_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
