#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 15「清空撤消数据」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    SendMessageW(w, EM_EMPTYUNDOBUFFER, 0, 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清空撤消数据",
    .m_szEgName = "EmptyUndoBuffer",
    .m_szExplain = "清除编辑框中为支持撤消上次更改操作所保存的所有数据，本命令执行后无法再撤消上次所更改的操作",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 15, iext2_fnEmptyUndoBuffer, iext2::run_command<implement>, command)
