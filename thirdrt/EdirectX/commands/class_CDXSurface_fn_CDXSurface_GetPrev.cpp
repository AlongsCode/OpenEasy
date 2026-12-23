#include "../library.hpp"

// 命令 183「取上个页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_183 {
constexpr abi::cmd_info command{
    .m_szName = "取上个页面",
    .m_szEgName = "GetPrev",
    .m_szExplain = "取当前页面的上一个页面",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(10),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 183, edirectx_fn_CDXSurface_GetPrev, dx::entry<183>, dx_meta_183::command)
