#include "command.hpp"

// 命令 2「取行文本」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const int line = args.integer(1);
    if (line < 0) return;
    const auto length = editor.send(SCI_LINELENGTH, line);
    if (!length) return;
    std::string buffer(static_cast<size_t>(length) + 1, '\0');
    editor.send(SCI_GETLINE, line, pointer(buffer.data()));
    result.m_pText = edk::host::clone_text(std::string_view(buffer.c_str()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行号",
        .m_szExplain = "待取行行号",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取行文本",
    .m_szEgName = "SetGetLine",
    .m_szExplain = "取代码风格编辑框中的指定行的文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(2, codestyleedit_fn_GetLine)
