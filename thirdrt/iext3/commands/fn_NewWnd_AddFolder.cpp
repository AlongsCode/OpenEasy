#include "../units/arguments.hpp"

// 命令 1「加入菜单」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    int pos = a.integer(2, int(u->folders.size()));
    if (pos < 0 || size_t(pos) > u->folders.size())
        return;
    Folder f;
    f.text = a.text(1);
    f.data = a.integer(3);
    u->folders.insert(u->folders.begin() + pos, std::move(f));
    if (u->num(Outlook::FolderIndex) >= pos)
        ++u->num(Outlook::FolderIndex);
    if (u->num(Outlook::FolderIndex) < 0)
        u->num(Outlook::FolderIndex) = pos;
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "菜单名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "菜单索引",
        .m_szExplain = "指定将加入的菜单所在位置。如果本参数省略，表示在所有菜单的最后加入菜单。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "菜单数值",
        .m_szExplain = "指定与该菜单相关联的附加数值，供用户自己使用。如果本参数省略，默认为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入菜单",
    .m_szEgName = "AddFolder",
    .m_szExplain = "加入一个新的菜单。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 1, iext3_fn_NewWnd_AddFolder, iext3::run_command<&implement>, command)
