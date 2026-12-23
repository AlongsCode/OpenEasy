#include "../library.hpp"

// 命令 205「取CD总长度」

#ifndef __E_STATIC_LIB
namespace dx_meta_205 {
constexpr abi::cmd_info command{
    .m_szName = "取CD总长度",
    .m_szEgName = "GetTotalLength",
    .m_szExplain = "取当前播放CD的总长度（单位：秒）。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 205, edirectx_fn_CDXMusicCd_GetTotalLength, dx::entry<205>, dx_meta_205::command)
