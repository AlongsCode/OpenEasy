#include "../units/arguments.hpp"

// 命令 17「清除」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    for (auto &f : u->folders)
        if (IsWindow(f.child)) {
            ShowWindow(f.child, SW_HIDE);
            SetParent(f.child, u->owner);
        }
    u->folders.clear();
    u->num(Outlook::FolderIndex) = u->num(Outlook::ItemIndex) = -1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清除",
    .m_szEgName = "RemoveAll",
    .m_szExplain = "删除所有菜单以及所有项目",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 17, iext3_fn_NewWnd_RemoveAll, iext3::run_command<&implement>, command)
