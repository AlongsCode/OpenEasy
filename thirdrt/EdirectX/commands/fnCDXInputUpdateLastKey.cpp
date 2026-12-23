#include "../library.hpp"

// 命令 16「刷新最后按键」

#ifndef __E_STATIC_LIB
namespace dx_meta_16 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否重置",
        .m_szExplain = "是否重置最后按键为0。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "刷新最后按键",
    .m_szEgName = "UpdateLastKey",
    .m_szExplain = "刷新最后按键,刷新后可用“取最后按键”方法得到此键值。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 16, edirectx_fnCDXInputUpdateLastKey, dx::entry<16>, dx_meta_16::command)
