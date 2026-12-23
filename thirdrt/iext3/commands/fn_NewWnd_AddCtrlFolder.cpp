#include "../units/arguments.hpp"

// 命令 18「加入组件菜单」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    HWND child = a.hwnd(2);
    if (!IsWindow(child) || child == u->window || IsChild(child, u->window))
        return;
    int pos = a.integer(3, int(u->folders.size()));
    if (pos < 0 || size_t(pos) > u->folders.size())
        return;
    Folder f;
    f.child = child;
    f.text = a.text(1);
    f.data = a.integer(4);
    u->folders.insert(u->folders.begin() + pos, std::move(f));
    if (u->num(Outlook::FolderIndex) >= pos)
        ++u->num(Outlook::FolderIndex);
    if (u->num(Outlook::FolderIndex) < 0)
        u->num(Outlook::FolderIndex) = pos;
    SetParent(child, u->window);
    SetWindowLongPtrW(child, GWL_STYLE,
                      (GetWindowLongPtrW(child, GWL_STYLE) & ~(WS_POPUP | WS_CAPTION)) | WS_CHILD);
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
        .m_szName = "窗口组件",
        .m_szExplain =
            "指定要加入的窗口组件。该窗口组件将被自动调整大小，以便恰好放置于菜单中。建议使用容器类窗口组件，如“分"
            "组框”“图片框”“外形框”等，容器类窗口组件中再可放其它组件。即使被加入的组件“可视”属性为“假”，必要时也会"
            "被显示出来。如果加入的是窗口，将自动取消其标题栏并禁止最大化、最小化和关闭。",
        .m_dtType = abi::sdt_all,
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
    .m_szName = "加入组件菜单",
    .m_szEgName = "AddCtrlFolder",
    .m_szExplain = "在指定位置添加新的菜单，该菜单可容纳普通窗口组件（而不能再容纳普通项目）。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 18, iext3_fn_NewWnd_AddCtrlFolder, iext3::run_command<&implement>, command)
