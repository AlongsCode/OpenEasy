#include "../library.hpp"

// 命令 107「页面构造函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_107 {
constexpr abi::cmd_info command{
    .m_szName = "页面构造函数",
    .m_szEgName = "SurfaceConstruct",
    .m_szExplain = "默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 107, edirectx_fn_CDXSurface_SurfaceConstruct, dx::entry<107>, dx_meta_107::command)
