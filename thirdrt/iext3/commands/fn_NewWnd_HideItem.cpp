#include "../units/arguments.hpp"

// 命令 30「隐藏项目」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    auto f = at(u->folders, a.integer(1, u->num(Outlook::FolderIndex)));
    if (!f)
        return;
    auto item = at(f->items, a.integer(2));
    if (!item)
        return;
    item->hidden = a.integer(3, 1) != 0;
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
        .m_szExplain = "索引从 0 开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "项目索引",
        .m_szExplain = "索引从 0 开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "隐藏吗",
        .m_szExplain = "如果本参数为“真”，表示隐藏项目；如果本参数为“假”，表示取消隐藏项目。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "隐藏项目",
    .m_szEgName = "HideItem",
    .m_szExplain = "隐藏或取消隐藏指定项目。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 30, iext3_fn_NewWnd_HideItem, iext3::run_command<&implement>, command)
