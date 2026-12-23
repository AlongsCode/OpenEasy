// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI opengl_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "F05D3E4CE9E84d0f82332D62BAF6447F",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 0,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "OPenGL支持库",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库实现了对OPenGL的支持。可以进行OPenGL的坐标变换、建模、测试运算、缓存、效果、纹理、显示列表、光栅、文字、特殊模型、载入三维模型文件、交互操作的操作。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor = "大连大有吴涛易语言软件开发有限公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86-0411-39895831",
    .m_szFax = "+86-0411-39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成!",
    .m_nDataTypeCount = 1,
    .m_nCategoryCount = 13,
    .m_szzCategory = "0000设备操作\0" "0000坐标变换\0" "0000建模操作\0" "0000测试运算\0" "0000缓存操作\0" "0000显示效果\0" "0000纹理图片\0" "0000显示列表\0" "0000光栅操作\0" "0000文字轮廓\0" "0000特殊模型\0" "0000其他\0" "0000交互操作\0",
    .m_nCmdCount = 126,
    .m_pfnNotify = &opengl_ProcessNotifyLib,
    .m_nLibConstCount = 166,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(OPenGL, library)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI opengl_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>("user32.lib\0gdi32.lib\0opengl32.lib\0glu32.lib\0");
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_OPenGL::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("opengl_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
