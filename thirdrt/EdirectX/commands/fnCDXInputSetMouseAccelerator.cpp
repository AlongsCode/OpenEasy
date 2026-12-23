#include "../library.hpp"

// 命令 60「置鼠标加速」

#ifndef __E_STATIC_LIB
namespace dx_meta_60 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否启用",
        .m_szExplain = "是否启用鼠标加速。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "左边界",
        .m_szExplain = "左边界",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "左边界速度",
        .m_szExplain = "左边界速度,在小于右边界时用这个速度。",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "右边界",
        .m_szExplain = "右边界",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "右边界速度",
        .m_szExplain = "右边界速度,在大于左边界时用这个速度。",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置鼠标加速",
    .m_szEgName = "SetMouseAccelerator",
    .m_szExplain = "设置鼠标的加速值。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 60, edirectx_fnCDXInputSetMouseAccelerator, dx::entry<60>, dx_meta_60::command)
