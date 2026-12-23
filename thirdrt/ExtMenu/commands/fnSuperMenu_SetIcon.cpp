#include "arguments.hpp"
#include "../units/menu.hpp"

// 命令 0「置菜单项图片」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace ExtMenu;
    Arguments a{args, argc};
    auto menu = a.unit<Menu>();
    if (!menu)
        return;
    if (!a.has(1))
        return;
    menu->set_icon(args[1].m_unit, a.integer(2, -1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲置图标的菜单项",
        .m_szExplain = "注意，目前不支持顶级菜单图片",
        .m_dtType = 0x00010003u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "该参数对应于本组件的“图片组”属性中的一个图片。－1代表没有图片",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置菜单项图片",
    .m_szEgName = "SetPic",
    .m_szExplain = "设置某个菜单项的标志图片",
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

EDK_DEFINE_NAMED_RAW_CMD(ExtMenu, 0, extmenu_fnSuperMenu_SetIcon, ExtMenu::run_command<&implement>, command)
