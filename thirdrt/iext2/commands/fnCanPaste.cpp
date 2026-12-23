#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 21「可否粘贴」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_bool = SendMessageW(w, EM_CANPASTE, 0, 0) != 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "可否粘贴",
    .m_szEgName = "CanPaste",
    .m_szExplain = "如果当前剪辑板中具有可以粘贴到编辑框中的数据，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 21, iext2_fnCanPaste, iext2::run_command<implement>, command)
