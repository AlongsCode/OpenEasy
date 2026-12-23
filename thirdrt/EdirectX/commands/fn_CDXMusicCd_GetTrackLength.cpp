#include "../library.hpp"

// 命令 207「取音轨长度」

#ifndef __E_STATIC_LIB
namespace dx_meta_207 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "音轨号",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取音轨长度",
    .m_szEgName = "GetTrackLength",
    .m_szExplain = "取指定音轨的长度（单位：秒）。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 207, edirectx_fn_CDXMusicCd_GetTrackLength, dx::entry<207>, dx_meta_207::command)
