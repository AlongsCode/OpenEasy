#include "../units/arguments.hpp"

// 命令 2「加入项目」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    auto f = at(u->folders, a.integer(2, u->num(Outlook::FolderIndex)));
    if (!f || f->child)
        return;
    int pos = a.integer(3, int(f->items.size()));
    if (pos < 0 || size_t(pos) > f->items.size())
        return;
    Item i;
    i.text = a.text(1);
    i.icon = a.integer(4, -1);
    i.data = a.integer(5);
    f->items.insert(f->items.begin() + pos, std::move(i));
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "菜单索引",
        .m_szExplain = "指定在哪个菜单中插入项目。索引从 0 开始。如果本参数省略，表示在当前菜单中插入项目。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "项目索引",
        .m_szExplain =
            "指定项目插入的位置。索引从 0 开始。如果本参数省略，表示在指定菜单（前一个参数）的最后插入项目。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "指定该项目所使用的图片。索引从 0 开始。如果本参数省略，默认为-1，表示不使用图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "项目数值",
        .m_szExplain = "指定与该项目相关联的附加数值，供用户自己使用。如果本参数省略，默认为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入项目",
    .m_szEgName = "AddItem",
    .m_szExplain = "在指定菜单中加入一个新的项目。调用本方法前，指定的菜单必须已经存在。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 2, iext3_fn_NewWnd_InsertItem, iext3::run_command<&implement>, command)
