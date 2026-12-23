// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI edb_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "46E94341933A462383A4DE26B146322C",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 7,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "数据库操作支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "通过 Windows ADO 访问已安装的数据提供程序，并读写 XML 和 ADTG 持久记录集。",
    .m_dwState = abi::LibState::IsDbLib,
    .m_szAuthor = "大有吴涛易语言软件公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)88995831",
    .m_szFax = "+86(0411)88995834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://dywt.com.cn",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 2,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 56,
    .m_pfnNotify = &edb_ProcessNotifyLib,
    .m_nLibConstCount = 64,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(eDB, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI edb_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_eDB::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>("comctl32.lib\0ole32.lib\0oleaut32.lib\0");
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("edb_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
