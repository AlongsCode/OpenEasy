// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI spec_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "A512548E76954B6E92C21055517615B0",
    .m_nMajorVersion = 3,
    .m_nMinorVersion = 1,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "特殊功能支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库提供部分相对特殊的命令，供易语言高级用户使用。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 0,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 4,
    .m_szzCategory = "0000系统处理\0" "0000程序调试\0" "0000其他\0" "0000附加\0",
    .m_nCmdCount = 16,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &spec_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 0,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(spec, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI spec_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
    case abi::NotifyLib::FreeLibData:
        edk_lib::spec::run_cleanups();
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_spec::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("spec_ProcessNotifyLib");
    case abi::NotifyLib::GetDependentLibs:
#ifdef _WIN32
        return reinterpret_cast<abi::notify_ret_t>(
            "winmm.lib\0"
            "user32.lib\0"
        );
#else
        return abi::nr_err;
#endif
#endif
    default:
        return abi::nr_err;
    }
}
