// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI iconv_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{A0005538-9391-4dd9-B4D6-8EB7B9360F08}",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "编码转换支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库在转换编码时使用 GNU libiconv 1.19.1 版，支持现有绝大多数编码和字符集。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "OpenEasy",
    .m_nDataTypeCount = 0,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000编码转换\0",
    .m_nCmdCount = 4,
    .m_pfnNotify = &iconv_ProcessNotifyLib,
    .m_nLibConstCount = 116,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(iconv, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI iconv_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::FreeLibData:
        conversion::clear();
        return abi::nr_ok;
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_iconv::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("iconv_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
