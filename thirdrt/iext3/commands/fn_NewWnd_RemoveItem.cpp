#include "../units/arguments.hpp"

// 命令 4「删除项目」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    auto f = at(u->folders, a.integer(2, u->num(Outlook::FolderIndex)));
    if (!f || !at(f->items, a.integer(1)))
        return;
    f->items.erase(f->items.begin() + a.integer(1));
    if (f == at(u->folders, u->num(Outlook::FolderIndex))) {
        auto &i = u->num(Outlook::ItemIndex);
        if (i == a.integer(1))
            i = -1;
        else if (i > a.integer(1))
            --i;
    }
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "索引从 0 开始。如果为-1，表示要删除指定菜单中的所有项目。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "菜单索引",
        .m_szExplain = "索引从 0 开始。如果本参数被省略，默认为当前选中菜单的索引。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除项目",
    .m_szEgName = "RemoveItem",
    .m_szExplain = "删除指定菜单中的指定项目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 4, iext3_fn_NewWnd_RemoveItem, iext3::run_command<&implement>, command)
