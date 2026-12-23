// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI iext3_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{B6F7542F-B8FE-46a8-9605-98856A687097}",
    .m_nMajorVersion = 3,
    .m_nMinorVersion = 1,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "扩展界面支持库三",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本库提供“卷帘式菜单”和“高级选择夹”控件。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86-0411-39895831",
    .m_szFax = "+86-0411-39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 2,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 111,
    .m_pfnNotify = &iext3_ProcessNotifyLib,
    .m_nLibConstCount = 1,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(iext3, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI iext3_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_iext3::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("iext3_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
