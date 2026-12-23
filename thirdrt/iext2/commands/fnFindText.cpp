#include "../units/arguments.hpp"
#include "../units/rich.hpp"
#include <commdlg.h>

// 命令 16「寻找」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    auto text = edk::os::to_wide(a.text(4));
    FINDTEXTEXW f{{a.integer(1), -1}, text.c_str(), {}};
    r->m_int = static_cast<int>(SendMessageW(
        w, EM_FINDTEXTEXW, FR_DOWN | (a.integer(2, 1) ? FR_MATCHCASE : 0) | (a.integer(3) ? FR_WHOLEWORD : 0),
        (LPARAM)&f));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "起始寻找位置",
        .m_szExplain = "参数值为以 0 开始的字符位置索引，如果被省略，则默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否区分大小写",
        .m_szExplain = "指定寻找时是否区分大小写英文字母，如果被省略，则默认值为真",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否匹配单词",
        .m_szExplain = "指定寻找时是否只允许单词才能匹配，如果被省略，则默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲寻找文本",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "寻找",
    .m_szEgName = "Find",
    .m_szExplain = "在编辑框中寻找指定的文本，如找到则返回该文本首字符所处的位置索引（从0开始），未找到则返回-1",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 16, iext2_fnFindText, iext2::run_command<implement>, command)
