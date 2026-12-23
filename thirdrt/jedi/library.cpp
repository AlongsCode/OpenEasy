// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI jedi_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}",
    .m_nMajorVersion = 1,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 2,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "jedi",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库封装了优秀的开源项目JEDI中的部分VCL组件，http://www.delphi-jedi.org",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = nullptr,
    .m_szAddress = nullptr,
    .m_szPhoto = nullptr,
    .m_szFax = nullptr,
    .m_szEmail = nullptr,
    .m_szHomePage = "www.dywt.com.cn",
    .m_szOther = "",
    .m_nDataTypeCount = 6,
    .m_nCategoryCount = 2,
    .m_szzCategory = "0000分类1\0" "0000分类2\0",
    .m_nCmdCount = 9,
    .m_pfnNotify = &jedi_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(jedi, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI jedi_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_jedi::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("jedi_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
