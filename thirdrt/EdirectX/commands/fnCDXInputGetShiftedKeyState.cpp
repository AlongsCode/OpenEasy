#include "../library.hpp"

// 命令 45「取上下档键状态」

#ifndef __E_STATIC_LIB
namespace dx_meta_45 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "要测试的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取上下档键状态",
    .m_szEgName = "GetShiftedKeyState",
    .m_szExplain = "获取上下档键的状态。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 45, edirectx_fnCDXInputGetShiftedKeyState, dx::entry<45>, dx_meta_45::command)
