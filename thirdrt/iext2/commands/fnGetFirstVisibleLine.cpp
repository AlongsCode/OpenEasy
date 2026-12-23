#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 3「取首可视行」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_int = static_cast<int>(SendMessageW(w, EM_GETFIRSTVISIBLELINE, 0, 0));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取首可视行",
    .m_szEgName = "GetFirstVisibleLine",
    .m_szExplain = "返回编辑框中当前顶部可见第一行的行号，行号值从 0 开始",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 3, iext2_fnGetFirstVisibleLine, iext2::run_command<implement>, command)
