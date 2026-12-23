#include "../library.hpp"

// 命令 262「取用户定义类型」

#ifndef __E_STATIC_LIB
namespace dx_meta_262 {
constexpr abi::cmd_info command{
    .m_szName = "取用户定义类型",
    .m_szEgName = "GetType",
    .m_szExplain = "取用户定义的类型。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 262, edirectx_fn_CDXSprite_GetType, dx::entry<262>, dx_meta_262::command)
