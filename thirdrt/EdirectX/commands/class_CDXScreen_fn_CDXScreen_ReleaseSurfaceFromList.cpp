#include "../library.hpp"

// 命令 96「释放链表中页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_96 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页面",
        .m_szExplain = "欲释放的存在于链表中的页面",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "释放链表中页面",
    .m_szEgName = "ReleaseSurfaceFromList",
    .m_szExplain = "从页面链表中释放指定的参数页面",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 96, edirectx_fn_CDXScreen_ReleaseSurfaceFromList, dx::entry<96>, dx_meta_96::command)
