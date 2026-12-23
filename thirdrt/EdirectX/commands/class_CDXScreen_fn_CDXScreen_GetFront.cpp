#include "../library.hpp"

// 命令 82「取前端页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_82 {
constexpr abi::cmd_info command{
    .m_szName = "取前端页面",
    .m_szEgName = "GetFront",
    .m_szExplain = "取屏幕的前端页面",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(10),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 82, edirectx_fn_CDXScreen_GetFront, dx::entry<82>, dx_meta_82::command)
