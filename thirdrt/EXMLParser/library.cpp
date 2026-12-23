// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"
#include "exml_api.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI exmlparser_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "BE2297B7415349c8A55BC9DFEB6DD11A",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 2,
    .m_nBuildNumber = 1,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "XML解析支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "提供对W3C标准XML文件的读写支持。支持BASE64编码文本和CDATA文本，兼容ANSI、GB2312、GBK、GB18030、UTF-8、UTF-16及UTF-32编码。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 1,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000匹配通配符\0",
    .m_nCmdCount = 40,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &exmlparser_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 0,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(EXMLParser, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI exmlparser_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
    case abi::NotifyLib::FreeLibData:
        edk_lib::exml_lib::shutdown_all_trees();
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_EXMLParser::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("exmlparser_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
