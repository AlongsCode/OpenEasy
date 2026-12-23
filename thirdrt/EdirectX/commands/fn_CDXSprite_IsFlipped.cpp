#include "../library.hpp"

// 命令 282「是否被攻击」

#ifndef __E_STATIC_LIB
namespace dx_meta_282 {
constexpr abi::cmd_info command{
    .m_szName = "是否被攻击",
    .m_szEgName = "IsFlipped",
    .m_szExplain = "检测精灵是否被攻击。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 282, edirectx_fn_CDXSprite_IsFlipped, dx::entry<282>, dx_meta_282::command)
