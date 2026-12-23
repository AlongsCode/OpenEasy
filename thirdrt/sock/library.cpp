// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI sock_ProcessNotifyLib(
    abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "A6B983789F624b2cBDFD7D671249C097",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 2,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "网络通讯支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库实现对网络通讯的支持",
    .m_dwState = abi::LibState::IsDbLib | static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 4,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000网络通讯\0",
    .m_nCmdCount = 23,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &sock_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 0,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(sock, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI sock_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
    case abi::NotifyLib::FreeLibData:
        edk_lib::sock_lib::cleanup_all();
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_sock::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("sock_ProcessNotifyLib");
    case abi::NotifyLib::GetDependentLibs:
#ifdef _WIN32
        return reinterpret_cast<abi::notify_ret_t>("ws2_32.lib\0");
#else
        return abi::nr_err;
#endif
#endif
    default:
        return abi::nr_err;
    }
}
