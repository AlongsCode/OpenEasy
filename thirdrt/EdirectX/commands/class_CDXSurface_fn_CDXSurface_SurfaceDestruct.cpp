#include "../library.hpp"

// 命令 108「页面析构函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_108 {
constexpr abi::cmd_info command{
    .m_szName = "页面析构函数",
    .m_szEgName = "SurfaceDestruct",
    .m_szExplain = "默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 108, edirectx_fn_CDXSurface_SurfaceDestruct, dx::entry<108>, dx_meta_108::command)
