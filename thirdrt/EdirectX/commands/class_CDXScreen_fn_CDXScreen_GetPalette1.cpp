#include "../library.hpp"

// 命令 73「取调色板」

#ifndef __E_STATIC_LIB
namespace dx_meta_73 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "开始位置",
        .m_szExplain = "欲取调色板中单元的起始位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数量",
        .m_szExplain = "欲取调色板中单元的数量",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "调色板单元",
        .m_szExplain = "取出的调色板单元数组，作为返回值",
        .m_dtType = abi::local_type(11),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取调色板",
    .m_szEgName = "GetPalette",
    .m_szExplain = "取指定位置和数量的调色板单元",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 73, edirectx_fn_CDXScreen_GetPalette1, dx::entry<73>, dx_meta_73::command)
