#include "../library.hpp"

// 命令 255「取当前祯」

#ifndef __E_STATIC_LIB
namespace dx_meta_255 {
constexpr abi::cmd_info command{
    .m_szName = "取当前祯",
    .m_szEgName = "GetFrame",
    .m_szExplain = "取精灵的当前祯。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 255, edirectx_fn_CDXSprite_GetFrame, dx::entry<255>, dx_meta_255::command)
