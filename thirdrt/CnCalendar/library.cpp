// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI cncalendar_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{18C0788E-59AE-4112-B452-6BF0C1B727FB}",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 1,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "农历日期支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "目前所支持的日期范围为1902-2047年，以后会进一步扩充。自辛丑年正月初一[1901-2-19]至戊辰年冬月廿七[2048-12-31]期间的所有日期，均已与万年历逐一核对，可放心使用。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = nullptr,
    .m_szAddress = nullptr,
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 11,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000农历日期处理\0",
    .m_nCmdCount = 53,
    .m_pfnNotify = &cncalendar_ProcessNotifyLib,
    .m_nLibConstCount = 1,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(CnCalendar, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI cncalendar_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_CnCalendar::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("cncalendar_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
