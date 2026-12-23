#include "../units/arguments.hpp"

// 命令 12「取项目数值」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    auto f = at(u->folders, a.integer(2, u->num(Outlook::FolderIndex)));
    if (!f)
        return;
    auto item = at(f->items, a.integer(1));
    if (!item)
        return;
    r->m_int = item->data;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "索引从 0 开始。",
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
    .m_szName = "取项目数值",
    .m_szEgName = "GetItemData",
    .m_szExplain = "获取指定菜单中的指定项目的数值。失败返回 0。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 12, iext3_fn_NewWnd_GetItemData, iext3::run_command<&implement>, command)
