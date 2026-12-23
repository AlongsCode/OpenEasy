#include "../units/arguments.hpp"

// 命令 28「隐藏菜单」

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
    f->hidden = a.integer(2, 1) != 0;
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
        .m_szName = "隐藏吗",
        .m_szExplain = "如果本参数为“真”，表示隐藏菜单；如果本参数为“假”，表示取消隐藏菜单。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "隐藏菜单",
    .m_szEgName = "HideFolder",
    .m_szExplain = "隐藏或取消隐藏指定菜单。被隐藏的菜单不可见，且不可被设置为当前菜单。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 28, iext3_fn_NewWnd_HideFolder, iext3::run_command<&implement>, command)
