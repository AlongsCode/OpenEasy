#include "../library.hpp"

// 命令 259「置用户定义状态」

#ifndef __E_STATIC_LIB
namespace dx_meta_259 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "用户定义状态",
        .m_szExplain = "用户自定义状态。如行走、跳跃等等。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置用户定义状态",
    .m_szEgName = "SetState",
    .m_szExplain = "设置用户自定义状态。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 259, edirectx_fn_CDXSprite_SetState, dx::entry<259>, dx_meta_259::command)
