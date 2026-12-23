#include "../library.hpp"

// 命令 208「播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_208 {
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
    .m_szName = "播放",
    .m_szEgName = "Play",
    .m_szExplain = "播放CD的指定音轨。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 208, edirectx_fn_CDXMusicCd_Play, dx::entry<208>, dx_meta_208::command)
