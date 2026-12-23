#include "../library.hpp"

// 命令 252「取精灵X速度」

#ifndef __E_STATIC_LIB
namespace dx_meta_252 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵X速度",
    .m_szEgName = "GetVelX",
    .m_szExplain = "取精灵在X轴上的移动速度。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 252, edirectx_fn_CDXSprite_GetVelX, dx::entry<252>, dx_meta_252::command)
