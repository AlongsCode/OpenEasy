// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI espeechengine_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "4AA6F3ADE9264fbe8B618A1FCD60364F",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "文本语音转换支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "使用 Windows SAPI 提供文本朗读、WAV 输出与语音识别。发音和识别语言随系统安装的引擎而定。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 3,
    .m_nCategoryCount = 0,
    .m_szzCategory = nullptr,
    .m_nCmdCount = 17,
    .m_pfnNotify = &espeechengine_ProcessNotifyLib,
    .m_nLibConstCount = 0,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(ESpeechEngine, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI espeechengine_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_ESpeechEngine::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>("comctl32.lib\0ole32.lib\0sapi.lib\0");
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("espeechengine_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
