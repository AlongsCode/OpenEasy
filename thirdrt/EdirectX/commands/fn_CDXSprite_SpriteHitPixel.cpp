#include "../library.hpp"

// 命令 281「SpriteHitPixel」

#ifndef __E_STATIC_LIB
namespace dx_meta_281 {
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
    .m_szName = "SpriteHitPixel",
    .m_szEgName = "SpriteHitPixel",
    .m_szExplain = "This function first performs a bounding box collision detection check and if the 2 bounding boxes are coliding it then performs a pixel level collision detection check.。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 281, edirectx_fn_CDXSprite_SpriteHitPixel, dx::entry<281>, dx_meta_281::command)
