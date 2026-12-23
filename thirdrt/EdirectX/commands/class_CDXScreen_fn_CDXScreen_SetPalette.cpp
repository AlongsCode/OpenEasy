#include "../library.hpp"

// 命令 72「设置调色板」

#ifndef __E_STATIC_LIB
namespace dx_meta_72 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "开始位置",
        .m_szExplain = "欲设置调色板中单元的起始位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数量",
        .m_szExplain = "欲设置调色板中单元的数量",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "调色板单元",
        .m_szExplain = "欲设置的调色板单元数组",
        .m_dtType = abi::local_type(11),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "设置调色板",
    .m_szEgName = "SetPalette",
    .m_szExplain = "设置指定数量的调色板单元",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 72, edirectx_fn_CDXScreen_SetPalette, dx::entry<72>, dx_meta_72::command)
