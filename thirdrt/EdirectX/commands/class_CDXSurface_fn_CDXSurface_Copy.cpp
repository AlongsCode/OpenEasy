#include "../library.hpp"

// 命令 192「复制」

#ifndef __E_STATIC_LIB
namespace dx_meta_192 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "源页面",
        .m_szExplain = "复制的源页面",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制",
    .m_szEgName = "Copy",
    .m_szExplain = "从参数页面拷贝数据到当前页面",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 192, edirectx_fn_CDXSurface_Copy, dx::entry<192>, dx_meta_192::command)
