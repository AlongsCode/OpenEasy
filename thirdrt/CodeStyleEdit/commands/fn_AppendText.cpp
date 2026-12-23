#include "command.hpp"

// 命令 9「追加文本」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    const auto text = args.text(1);
    const int requested = args.integer(2, -1);
    if (requested < -1) return;
    auto length = requested == -1 ? text.size() : std::min(text.size(), static_cast<size_t>(requested));
    if (length) editor.send(SCI_APPENDTEXT, length, pointer(text.data()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文本",
        .m_szExplain = "待追加的文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "追加长度",
        .m_szExplain = "追加到结尾的文本长度，为-1时追加完整文本",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "追加文本",
    .m_szEgName = "AppendText",
    .m_szExplain = "在文档结尾追加文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(9, codestyleedit_fn_AppendText)
