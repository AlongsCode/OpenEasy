#include "../units/arguments.hpp"

// 命令 3「删除菜单」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    int i = a.integer(1);
    auto f = at(u->folders, i);
    if (!f)
        return;
    if (IsWindow(f->child)) {
        ShowWindow(f->child, SW_HIDE);
        SetParent(f->child, u->owner);
    }
    u->folders.erase(u->folders.begin() + i);
    auto &selected = u->num(Outlook::FolderIndex);
    if (selected > i)
        --selected;
    else if (selected == i)
        selected = std::min(i, int(u->folders.size()) - 1);
    u->num(Outlook::ItemIndex) = -1;
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "菜单索引",
        .m_szExplain = "索引从 0 开始。如果为-1，表示要删除所有菜单（相当于调用“清除()”）。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除菜单",
    .m_szEgName = "RemoveFolder",
    .m_szExplain = "删除指定的菜单",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 3, iext3_fn_NewWnd_RemoveFolder, iext3::run_command<&implement>, command)
