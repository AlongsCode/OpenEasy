#include "../library.hpp"

// 命令 258「取延迟」

#ifndef __E_STATIC_LIB
namespace dx_meta_258 {
constexpr abi::cmd_info command{
    .m_szName = "取延迟",
    .m_szEgName = "GetDelay",
    .m_szExplain = "取两祯之间的延时。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 258, edirectx_fn_CDXSprite_GetDelay, dx::entry<258>, dx_meta_258::command)
