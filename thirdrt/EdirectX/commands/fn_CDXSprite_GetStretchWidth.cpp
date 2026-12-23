#include "../library.hpp"

// 命令 273「取精灵拉伸宽度」

#ifndef __E_STATIC_LIB
namespace dx_meta_273 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵拉伸宽度",
    .m_szEgName = "GetStretchWidth",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 273, edirectx_fn_CDXSprite_GetStretchWidth, dx::entry<273>, dx_meta_273::command)
