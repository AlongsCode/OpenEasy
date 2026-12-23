#include "../library.hpp"

// 命令 94「加入页面链表」

#ifndef __E_STATIC_LIB
namespace dx_meta_94 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页面",
        .m_szExplain = "欲加入内部页面链表的页面",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入页面链表",
    .m_szEgName = "AddSurfaceToList",
    .m_szExplain = "将参数页面加入到内部的页面链表",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 94, edirectx_fn_CDXScreen_AddSurfaceToList, dx::entry<94>, dx_meta_94::command)
