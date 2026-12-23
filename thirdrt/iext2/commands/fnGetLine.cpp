#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 2「取行文本」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    int line = a.integer(1);
    LONG pos = static_cast<LONG>(SendMessageW(w, EM_LINEINDEX, line, 0));
    if (pos < 0)
        return;
    LONG len = static_cast<LONG>(SendMessageW(w, EM_LINELENGTH, pos, 0));
    std::wstring text(size_t(len) + 1, L'\0');
    TEXTRANGEW range{{pos, pos + len}, text.data()};
    text.resize(SendMessageW(w, EM_GETTEXTRANGE, 0, (LPARAM)&range));
    r->m_pText = edk::host::clone_text(edk::os::from_wide(text));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行号",
        .m_szExplain = "行号从 0 开始，用作指定编辑框中的某一行。即：0 指定第一行，1 指定第二行，依此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取行文本",
    .m_szEgName = "GetLine",
    .m_szExplain = "返回编辑框中指定行的文本内容",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 2, iext2_fnGetLine, iext2::run_command<implement>, command)
