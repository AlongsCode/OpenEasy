#include "../library.hpp"

// 命令 253「取精灵Y速度」

#ifndef __E_STATIC_LIB
namespace dx_meta_253 {
constexpr abi::cmd_info command{
    .m_szName = "取精灵Y速度",
    .m_szEgName = "GetVelY",
    .m_szExplain = "取精灵在Y轴上的移动速度。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 253, edirectx_fn_CDXSprite_GetVelY, dx::entry<253>, dx_meta_253::command)
