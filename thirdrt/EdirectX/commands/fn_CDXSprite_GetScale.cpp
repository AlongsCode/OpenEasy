#include "../library.hpp"

// 命令 266「取精灵比例」

#ifndef __E_STATIC_LIB
namespace dx_meta_266 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵比例",
    .m_szEgName = "GetScale",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_float,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 266, edirectx_fn_CDXSprite_GetScale, dx::entry<266>, dx_meta_266::command)
