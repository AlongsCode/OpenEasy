#include "../library.hpp"

// 命令 220「声音重放开关」

#ifndef __E_STATIC_LIB
namespace dx_meta_220 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "重放开关",
        .m_szExplain = "真为开；假为关。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "声音重放开关",
    .m_szEgName = "SetSoundOn",
    .m_szExplain = "设置声音重放开关。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 220, edirectx_fn_CDXSound_SetSoundOn, dx::entry<220>, dx_meta_220::command)
