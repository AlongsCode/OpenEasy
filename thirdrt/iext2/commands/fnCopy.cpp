#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 17「复制」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    SendMessageW(w, WM_COPY, 0, 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "复制",
    .m_szEgName = "Copy",
    .m_szExplain = "将现行被选择文本复制到剪辑板",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 17, iext2_fnCopy, iext2::run_command<implement>, command)
