#include "../library.hpp"

// 命令 277「取下一个精灵」

#ifndef __E_STATIC_LIB
namespace dx_meta_277 {
constexpr abi::cmd_info command{
    .m_szName = "取下一个精灵",
    .m_szEgName = "GetNext",
    .m_szExplain = "取当前精灵的下一个精灵对象。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 277, edirectx_fn_CDXSprite_GetNext, dx::entry<277>, dx_meta_277::command)
