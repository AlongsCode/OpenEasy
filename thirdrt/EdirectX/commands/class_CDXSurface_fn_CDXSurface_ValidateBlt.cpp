#include "../library.hpp"

// 命令 129「调整参数」

#ifndef __E_STATIC_LIB
namespace dx_meta_129 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目标页面",
        .m_szExplain = "",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横坐标",
        .m_szExplain = "目标页面上的横坐标值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain = "目标页面上的纵坐标值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "矩形区域",
        .m_szExplain = "源页面上的矩形区域",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "调整参数",
    .m_szEgName = "ValidateBlt",
    .m_szExplain = "根据源页面和目的页面的大小调整参数值",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 129, edirectx_fn_CDXSurface_ValidateBlt, dx::entry<129>, dx_meta_129::command)
