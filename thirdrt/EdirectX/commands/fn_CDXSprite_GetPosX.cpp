#include "../library.hpp"

// 命令 249「取精灵横坐标」

#ifndef __E_STATIC_LIB
namespace dx_meta_249 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵横坐标",
    .m_szEgName = "GetPosX",
    .m_szExplain = "取精灵当前的X坐标。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 249, edirectx_fn_CDXSprite_GetPosX, dx::entry<249>, dx_meta_249::command)
