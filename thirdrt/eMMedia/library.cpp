// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI emmedia_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "824F144B108A4bcbB966F45670D42A00",
    .m_nMajorVersion = 3,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "多媒体支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 8,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 81,
    .m_pfnNotify = &emmedia_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(eMMedia, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI emmedia_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_eMMedia::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("emmedia_ProcessNotifyLib");
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>("comctl32.lib\0winmm.lib\0msacm32.lib\0ole32.lib\0mfplat.lib\0mfreadwrite.lib\0mfuuid.lib\0");
#endif
    default:
        return abi::nr_err;
    }
}
