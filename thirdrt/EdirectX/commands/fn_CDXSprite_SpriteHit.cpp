#include "../library.hpp"

// 命令 280「是否碰撞」

#ifndef __E_STATIC_LIB
namespace dx_meta_280 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "精灵对象",
        .m_szExplain = "",
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "是否碰撞",
    .m_szEgName = "SpriteHit",
    .m_szExplain = "检测两个精灵之间是否产生碰撞。如果指定的精灵与当前精灵产生了碰撞，返回真；否则返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 280, edirectx_fn_CDXSprite_SpriteHit, dx::entry<280>, dx_meta_280::command)
