// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI iext_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

    constexpr abi::lib_info library = {
        .m_dwLibFormatVer = abi::lib_format_ver,
        .m_szGuid = "27bb20fdd3e145e4bee3db39ddd6e64c",
        .m_nMajorVersion = 2,
        .m_nMinorVersion = 0,
        .m_nBuildNumber = 4,
        .m_nRqSysMajorVer = 6,
        .m_nRqSysMinorVer = 0,
#ifdef EASY_SUPPORT_ERT
        .m_nRqSysKrnlLibMajorVer = 1,
#else
        .m_nRqSysKrnlLibMajorVer = 6,
#endif
        .m_nRqSysKrnlLibMinorVer = 0,
        .m_szName = "扩展界面支持库一",
        .m_nLanguage = abi::lang::utf8,
        .m_szExplain = "提供树型框、状态条、工具条、超级列表框和透明标签。",
        .m_dwState = abi::LibState::None,
        .m_szAuthor = "大有吴涛易语言软件公司",
        .m_szZipCode = "116001",
        .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
        .m_szPhoto = "+86(0411)39895831",
        .m_szFax = "+86(0411)39895834",
        .m_szEmail = "service@dywt.com.cn",
        .m_szHomePage = "http://www.eyuyan.com",
        .m_szOther = "祝您一帆风顺，心想事成！",
        .m_nDataTypeCount = 5,
        .m_nCategoryCount = 0,
        .m_szzCategory = nullptr,
        .m_nCmdCount = 93,
        .m_pfnNotify = &iext_ProcessNotifyLib,
        .m_nLibConstCount = 16,
        .m_szzDependFiles = nullptr,
    };

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(iext, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI iext_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetDependentLibs:
        return abi::NotifyPtr("comctl32.lib\0shlwapi.lib\0");
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_iext::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("iext_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
