#include "../library.hpp"

// 命令 47「取键值」

#ifndef __E_STATIC_LIB
namespace dx_meta_47 {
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
    .m_szName = "取键值",
    .m_szEgName = "GetKeyRaw",
    .m_szExplain = "获取键的立即值。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 47, edirectx_fnCDXInputGetKeyRaw, dx::entry<47>, dx_meta_47::command)
