#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 13「撤消」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    SendMessageW(w, EM_UNDO, 0, 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "撤消",
    .m_szEgName = "Undo",
    .m_szExplain = "撤消编辑框中最后一次的更改操作",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 13, iext2_fnUndo, iext2::run_command<implement>, command)
