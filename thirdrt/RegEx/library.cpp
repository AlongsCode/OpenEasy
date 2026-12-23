// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI regex_ProcessNotifyLib(
    abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "684944CB04624eb7BD5412A519421D34",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "正则表达式支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "该支持库实现了对正则表达式（Regular Expression）的支持。注意，本支持库中的所有命令均为高级命令，要求使用者具有一定的正则表达式知识基础。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_szAuthor = "大有吴涛易语言软件公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 2,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 17,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &regex_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 0,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(RegEx, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI regex_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_RegEx::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("regex_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
