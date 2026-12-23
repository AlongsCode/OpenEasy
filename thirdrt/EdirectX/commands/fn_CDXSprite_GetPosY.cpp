#include "../library.hpp"

// 命令 250「取精灵纵坐标」

#ifndef __E_STATIC_LIB
namespace dx_meta_250 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵纵坐标",
    .m_szEgName = "GetPosY",
    .m_szExplain = "取精灵当前的Y坐标。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 250, edirectx_fn_CDXSprite_GetPosY, dx::entry<250>, dx_meta_250::command)
