#include "../units/arguments.hpp"

// 命令 32「删除子夹」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    int i = a.integer(1);
    if (!at(u->pages, i))
        return;
    u->pages.erase(u->pages.begin() + i);
    auto &selected = u->num(Tabs::PageIndex);
    if (selected > i)
        --selected;
    else if (selected == i)
        selected = std::min(i, int(u->pages.size()) - 1);
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲删除的“动态加入的”子夹。子夹索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除子夹",
    .m_szEgName = "DeletePage",
    .m_szExplain = "删除指定位置处的“动态加入的”子夹。注意：本方法只能删除使用“加入子夹()"
                   "”动态加入的子夹，而不能删除在设计期加入的子夹；如果当前只有一个可视子夹，则该子夹不能被删除。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 32, iext3_fn_PageCtrl_DeletePage, iext3::run_command<&implement>, command)
