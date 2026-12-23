#include "../library.hpp"

// 命令 260「取用户定义状态」

#ifndef __E_STATIC_LIB
namespace dx_meta_260 {
constexpr abi::cmd_info command{
    .m_szName = "取用户定义状态",
    .m_szEgName = "GetState",
    .m_szExplain = "取用户自定义状态。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 260, edirectx_fn_CDXSprite_GetState, dx::entry<260>, dx_meta_260::command)
