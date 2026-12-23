#include "arguments.hpp"
#include "../units/menu.hpp"

// 命令 1「置侧条图片」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace ExtMenu;
    Arguments a{args, argc};
    auto menu = a.unit<Menu>();
    if (!menu)
        return;
    if (!a.has(1))
        return;
    menu->set_band(args[1].m_unit, a.bytes(2), a.integer(3) != 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "父菜单项",
        .m_szExplain =
            "如果该菜单项下有子菜单，则参数2指定的图片将作为其侧条图片；如果该菜单项下无子菜单，本命令无效。",
        .m_dtType = 0x00010003u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图片数据",
        .m_szExplain = "参数值可以为 .JPG、.GIF、.BMP、.DIB、.ICO、.CUR "
                       "等等被支持格式的图片数据、图片资源。空字节集代表删除图片",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图片高度自适应",
        .m_szExplain = "在显示时，是否自动缩放图片的高度以适应菜单的高度。如果为空则默认为“假”",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置侧条图片",
    .m_szEgName = "SetBandPic",
    .m_szExplain = "设置某个菜单或子菜单的侧条图片",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ExtMenu, 1, extmenu_fnSuperMenu_SetBandPic, ExtMenu::run_command<&implement>, command)
