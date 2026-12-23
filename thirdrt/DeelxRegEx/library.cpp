// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI DeelxRegEx_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "6CE139EAF3484af3AE10E402BB263AB8",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 3,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "正则表达式支持库(Deelx版)",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "该支持库封装了DEELX正则表达式引擎（v1.2）,实现了支持 单行模式(SINGLELINE)、多行模式(MULTILINE)、全局模式(GLOBAL)、忽略大小写(IGNORECASE)、从右向左(RIGHTTOLEFT)、扩展模式(EXTENDED) 等常见匹配模式。支持与 Perl 兼容的正则表达式语法。注意，本支持库中的所有命令均为高级命令，要求使用者具有一定的正则表达式知识基础。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "邓学彬(泪闯天涯)\r\n　　　　　王家元(带眼镜de狼)",
    .m_szZipCode = "",
    .m_szAddress = "",
    .m_szPhoto = "",
    .m_szFax = "",
    .m_szEmail = "",
    .m_szHomePage = "",
    .m_szOther = "免费授权给易语言公司发布",
    .m_nDataTypeCount = 6,
    .m_nCategoryCount = 1,
    .m_szzCategory = "0000全局命令\0",
    .m_nCmdCount = 44,
    .m_pfnNotify = &DeelxRegEx_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(DeelxRegEx, library, abi::OsFlag::Android)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI DeelxRegEx_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_DeelxRegEx::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("DeelxRegEx_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
