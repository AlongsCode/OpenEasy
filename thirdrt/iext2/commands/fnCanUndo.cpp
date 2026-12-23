#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 14「可否撤消」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_bool = SendMessageW(w, EM_CANUNDO, 0, 0) != 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "可否撤消",
    .m_szEgName = "CanUndo",
    .m_szExplain = "如果当前编辑框中存在可以被撤消的更改操作，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 14, iext2_fnCanUndo, iext2::run_command<implement>, command)
