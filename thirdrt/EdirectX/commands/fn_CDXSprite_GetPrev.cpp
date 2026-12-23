#include "../library.hpp"

// 命令 279「取上一个精灵」

#ifndef __E_STATIC_LIB
namespace dx_meta_279 {
constexpr abi::cmd_info command{
    .m_szName = "取上一个精灵",
    .m_szEgName = "GetPrev",
    .m_szExplain = "取当前精灵的上一个精灵对象。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 279, edirectx_fn_CDXSprite_GetPrev, dx::entry<279>, dx_meta_279::command)
