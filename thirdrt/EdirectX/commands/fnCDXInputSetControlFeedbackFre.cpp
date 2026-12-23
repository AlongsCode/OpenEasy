#include "../library.hpp"

// 命令 39「控制器开始振动」

#ifndef __E_STATIC_LIB
namespace dx_meta_39 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "频率",
        .m_szExplain = "控制器振动的频率,范围在-10000到10000之间。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "控制器开始振动",
    .m_szEgName = "StartFeedback",
    .m_szExplain = "控制器开始振动。注：调用此方法前必须先调用“置控制器独占”参数为真方法，将控制器制于独止模式下。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 39, edirectx_fnCDXInputSetControlFeedbackFre, dx::entry<39>, dx_meta_39::command)
