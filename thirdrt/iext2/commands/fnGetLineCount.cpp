#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 1「取行数」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_int = static_cast<int>(SendMessageW(w, EM_GETLINECOUNT, 0, 0));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取行数",
    .m_szEgName = "GetLineCount",
    .m_szExplain = "返回编辑框中当前内容的行数",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 1, iext2_fnGetLineCount, iext2::run_command<implement>, command)
