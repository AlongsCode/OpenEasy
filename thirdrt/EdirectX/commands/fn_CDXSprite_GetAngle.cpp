#include "../library.hpp"

// 命令 264「取精灵旋转角度」

#ifndef __E_STATIC_LIB
namespace dx_meta_264 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵旋转角度",
    .m_szEgName = "GetAngle",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 264, edirectx_fn_CDXSprite_GetAngle, dx::entry<264>, dx_meta_264::command)
