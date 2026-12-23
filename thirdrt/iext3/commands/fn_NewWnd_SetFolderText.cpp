#include "../units/arguments.hpp"

// 命令 9「置菜单名称」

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
    f->text = a.text(2);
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
        .m_szName = "菜单名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置菜单名称",
    .m_szEgName = "SetFolderText",
    .m_szExplain = "设置指定菜单的名称文本。调用本方法将引发“菜单名称被改变”事件。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 9, iext3_fn_NewWnd_SetFolderText, iext3::run_command<&implement>, command)
