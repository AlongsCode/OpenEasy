#include "../library.hpp"

// 命令 269「取阴影值」

#ifndef __E_STATIC_LIB
namespace dx_meta_269 {
constexpr abi::cmd_info command{
    .m_szName = "取阴影值",
    .m_szEgName = "GetShadowValue",
    .m_szExplain = "取当前阴影值。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 269, edirectx_fn_CDXSprite_GetShadowValue, dx::entry<269>, dx_meta_269::command)
