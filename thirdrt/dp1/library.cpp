// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。
#include "library.hpp"

#ifndef __E_STATIC_LIB
extern "C" abi::notify_ret_t EDK_WINAPI dp1_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {

constexpr abi::lib_info library = {
    .m_dwLibFormatVer = abi::lib_format_ver,
    .m_szGuid = "4BB4003860154917BC7D8230BF4FA58A",
    .m_nMajorVersion = 2,
    .m_nMinorVersion = 0,
    .m_nBuildNumber = 50,
    .m_nRqSysMajorVer = 6,
    .m_nRqSysMinorVer = 0,
    .m_nRqSysKrnlLibMajorVer = 6,
    .m_nRqSysKrnlLibMinorVer = 0,
    .m_szName = "数据操作支持库一",
    .m_nLanguage = abi::lang::utf8,
    .m_szExplain = "本支持库实现了数据压缩解压、数据完整性校验、数据加解密支持。",
    .m_dwState = static_cast<abi::LibState>(abi::lib_os(abi::os_win | abi::os_linux)),
    .m_szAuthor = "大有吴涛易语言软件公司",
    .m_szZipCode = "116001",
    .m_szAddress = "辽宁省大连市中山区人民路55号亚太国际金融中心",
    .m_szPhoto = "+86(0411)39895831",
    .m_szFax = "+86(0411)39895834",
    .m_szEmail = "service@dywt.com.cn",
    .m_szHomePage = "http://www.eyuyan.com",
    .m_szOther = "祝您一帆风顺，心想事成！",
    .m_nDataTypeCount = 0,
    .m_pDataType = nullptr,
    .m_nCategoryCount = 3,
    .m_szzCategory = "0000数据压缩解压\0" "0000数据完整性校验\0" "0000数据加解密\0",
    .m_nCmdCount = 7,
    .m_pBeginCmdInfo = nullptr,
    .m_pCmdsFunc = nullptr,
    .m_pfnRunAddInFn = nullptr,
    .m_szzAddInFnInfo = nullptr,
    .m_pfnNotify = &dp1_ProcessNotifyLib,
    .m_pfnSuperTemplate = nullptr,
    .m_szzSuperTemplateInfo = nullptr,
    .m_nLibConstCount = 2,
    .m_pLibConst = nullptr,
    .m_szzDependFiles = nullptr,
};

} // namespace

EDK_DEFINE_SCANNED_GETNEWINF(dp1, library, abi::OsFlag::Android)

// Legacy dynamic-only DLL exports required by Easy Language e.exe 5.9 (GetProcAddress
// for "MGetMD5" and "Compress"). Strictly omitted from __E_STATIC_LIB builds.
#if defined(_MSC_VER) && !defined(_WIN64)
__pragma(comment(linker, "/EXPORT:MGetMD5=_MGetMD5@12"))
__pragma(comment(linker, "/EXPORT:Compress=_Compress@16"))
#define EDK_DP1_LEGACY_EXPORT
#else
#define EDK_DP1_LEGACY_EXPORT EDK_EXPORT
#endif

extern "C" EDK_DP1_LEGACY_EXPORT void EDK_WINAPI MGetMD5(
    const std::uint8_t* pData, std::int32_t nLen, char* pOut) {
    edk_lib::dp1::md5_hex_to_buffer(
        (pData && nLen > 0) ? edk::bytes_view{ pData, static_cast<std::size_t>(nLen) } : edk::bytes_view{},
        pOut);
}

extern "C" EDK_DP1_LEGACY_EXPORT std::int32_t EDK_WINAPI Compress(
    std::uint8_t* pDest, std::uint32_t nDestLen, const std::uint8_t* pSrc, std::int32_t nSrcLen) {
    return edk_lib::dp1::compress_to_buffer(pDest, nDestLen, pSrc, nSrcLen);
}

#undef EDK_DP1_LEGACY_EXPORT
#endif

extern "C" abi::notify_ret_t EDK_WINAPI dp1_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_dp1::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("dp1_ProcessNotifyLib");
#endif
    default:
        return abi::nr_err;
    }
}
