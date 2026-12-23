// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI sqlite3_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "{E5D631FE-E3C9-4eb3-A687-C89598FE6691}",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 1,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "Sqlite3数据库支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "Sqlite数据库是一个小型关系型文件数据库；跨平台；支持SQL语句、事务、触发器、视图；速度相当快；小巧且不依赖任何额外的驱动程序。Sqlite数据库是本地数据库，不是网络数据库。\r\n    相对于易语言数据库，Sqlite数据库的优势是支持SQL语句、事务、触发器、视图；\r\n    相对于Microsoft Access，Sqlite数据库的优势是跨平台、无需额外驱动；\r\n    相对于其它非本地数据库，如Oracle、DB2、MS SQL Server、MySQL、PostgreSQL，Sqlite数据库具有小巧、速度快的优势。\r\n    目前使用的Sqlite版本是3.54.1，只要有可能，将随时跟踪并升级至Sqlite最新版本。\r\n    数据库内部文本编码为UTF-8。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 10,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000数据库\0",
    .m_nCmdCount = 230,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &sqlite3_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 0,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(sqlite3, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI sqlite3_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_sqlite3::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("sqlite3_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
