#include "../library.hpp"

// 命令 203「取音轨数」

#ifndef __E_STATIC_LIB
namespace dx_meta_203 {
constexpr abi::cmd_info command{
    .m_szName = "取音轨数",
    .m_szEgName = "GetNumberOfTracks",
    .m_szExplain = "取当前CD的音轨数量。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 203, edirectx_fn_CDXMusicCd_GetNumberOfTracks, dx::entry<203>, dx_meta_203::command)
