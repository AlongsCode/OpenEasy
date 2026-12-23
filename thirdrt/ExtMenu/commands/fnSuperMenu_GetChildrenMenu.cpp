#include "arguments.hpp"
#include "../units/menu.hpp"

// 命令 2「取子菜单」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace ExtMenu;
    Arguments a{args, argc};
    auto menu = a.unit<Menu>();
    if (!menu)
        return;
    auto children = menu->children(a.has(1) ? std::optional(args[1].m_unit) : std::nullopt);
    auto raw = static_cast<std::uint32_t *>(
        edk::host::alloc(2 * sizeof(std::uint32_t) + children.size() * sizeof(abi::munit)));
    if (!raw)
        return;
    raw[0] = 1;
    raw[1] = static_cast<std::uint32_t>(children.size());
    if (!children.empty())
        std::memcpy(raw + 2, children.data(), children.size() * sizeof(abi::munit));
    result->m_pAryData = raw;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "父菜单",
        .m_szExplain = "指定欲取其子菜单的菜单。如果此参数省略，代表取得所有顶级菜单",
        .m_dtType = 0x00010003u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子菜单",
    .m_szEgName = "GetChildrenMenu",
    .m_szExplain = "取得某个菜单的所有子菜单组件。如果参数指定的菜单没有子菜单，返回空数组（成员数为0）",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = 0x00010003u,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ExtMenu, 2, extmenu_fnSuperMenu_GetChildrenMenu, ExtMenu::run_command<&implement>,
                         command)
