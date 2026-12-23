#include "../library.hpp"

// 命令 271「取透明度」

#ifndef __E_STATIC_LIB
namespace dx_meta_271 {
constexpr abi::cmd_info command{
    .m_szName = "取透明度",
    .m_szEgName = "GetAlphaValue",
    .m_szExplain = "取当前透明度。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 271, edirectx_fn_CDXSprite_GetAlphaValue, dx::entry<271>, dx_meta_271::command)
