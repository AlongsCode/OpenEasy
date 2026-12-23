#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 9「取选择区字符格式」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_pCompoundData = char_format(w, true);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取选择区字符格式",
    .m_szEgName = "GetSelCharFormat",
    .m_szExplain = "返回当前选择区内首字符文本的字符格式",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::local_type(3),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 9, iext2_fnGetSelectionCharFormat, iext2::run_command<implement>, command)
