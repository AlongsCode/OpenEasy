// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifdef __E_STATIC_LIB
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI edk_vclbase_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{6793B367-79D9-43F3-88B7-5EB6CF04B618}",
    .m_nMajorVersion = 1,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 2,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "VCLBase",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "一个用Delphi开发的含VCL窗口控件的易语言支持库。其中用到了开源组件GIFImage，在此向作者Anders Melander和Finn Tolderlund表示感谢。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = nullptr,
    .m_szAddress = nullptr,
    .m_szPhoto = nullptr,
    .m_szFax = nullptr,
    .m_szEmail = nullptr,
    .m_szHomePage = "www.dywt.com.cn",
    .m_szOther = "",
    .m_nDataTypeCount = 20,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 35,
    .m_pfnNotify = &edk_vclbase_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(vclbase, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI edk_vclbase_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_vclbase::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("edk_vclbase_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}

