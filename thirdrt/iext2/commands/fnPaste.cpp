#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 20「粘贴」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    SendMessageW(w, WM_PASTE, 0, 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "粘贴",
    .m_szEgName = "Paste",
    .m_szExplain = "将剪辑板中的现行内容粘贴到光标位置",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 20, iext2_fnPaste, iext2::run_command<implement>, command)
