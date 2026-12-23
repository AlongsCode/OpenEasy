#include "../library.hpp"

// 命令 261「置用户定义类型」

#ifndef __E_STATIC_LIB
namespace dx_meta_261 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "用户定义类型",
        .m_szExplain = "用户自定义类型。如武器、健康等等。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置用户定义类型",
    .m_szEgName = "SetType",
    .m_szExplain = "设置置用户定义类型。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 261, edirectx_fn_CDXSprite_SetType, dx::entry<261>, dx_meta_261::command)
