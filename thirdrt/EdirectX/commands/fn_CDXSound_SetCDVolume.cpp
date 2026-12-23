#include "../library.hpp"

// 命令 224「置CD输出音量」

#ifndef __E_STATIC_LIB
namespace dx_meta_224 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "右声道音量",
        .m_szExplain = "必须为0-100之间的数字。",
        .m_dtType = abi::sdt_byte,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "左声道音量",
        .m_szExplain = "必须为0-100之间的数字。",
        .m_dtType = abi::sdt_byte,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置CD输出音量",
    .m_szEgName = "SetCDVolume",
    .m_szExplain = "设置CD输出音量。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 224, edirectx_fn_CDXSound_SetCDVolume, dx::entry<224>, dx_meta_224::command)
