#include "../library.hpp"

// 命令 93「改变颜色值」

#ifndef __E_STATIC_LIB
namespace dx_meta_93 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "颜色值",
        .m_szExplain = "改变的颜色值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "页面",
        .m_szExplain = "欲改变颜色值的页面。默认使用后台缓冲页面作为转换页面",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "改变颜色值",
    .m_szEgName = "MakeColor",
    .m_szExplain = "改变参数的颜色值适合被选择的颜色格式。返回改变后的颜色值。在8位的颜色模式下，颜色不会被转变",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 93, edirectx_fn_CDXScreen_MakeColor, dx::entry<93>, dx_meta_93::command)
