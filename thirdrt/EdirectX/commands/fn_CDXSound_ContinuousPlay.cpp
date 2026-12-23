#include "../library.hpp"

// 命令 217「连续播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_217 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否连续播放",
        .m_szExplain = "默认值为真。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "连续播放",
    .m_szEgName = "ContinuousPlay",
    .m_szExplain = "使混音器连续播放。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 217, edirectx_fn_CDXSound_ContinuousPlay, dx::entry<217>, dx_meta_217::command)
