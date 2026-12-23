#include "../library.hpp"

// 命令 214「使用3D」

#ifndef __E_STATIC_LIB
namespace dx_meta_214 {
constexpr abi::cmd_info command{
    .m_szName = "使用3D",
    .m_szEgName = "Enable3d",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 214, edirectx_fn_CDXSound_Enable3d, dx::entry<214>, dx_meta_214::command)
