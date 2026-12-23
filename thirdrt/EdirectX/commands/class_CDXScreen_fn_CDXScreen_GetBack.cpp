#include "../library.hpp"

// 命令 83「取后台页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_83 {
constexpr abi::cmd_info command{
    .m_szName = "取后台页面",
    .m_szEgName = "GetBack",
    .m_szExplain = "取屏幕的后台缓冲页面",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(10),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 83, edirectx_fn_CDXScreen_GetBack, dx::entry<83>, dx_meta_83::command)
