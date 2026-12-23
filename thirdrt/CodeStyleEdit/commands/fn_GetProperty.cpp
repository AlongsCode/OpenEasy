#include "command.hpp"

// 命令 177「取属性」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const auto key = pointer(string_arg(args, 1));
    const auto length = editor.send(SCI_GETPROPERTY, key);
    if (length < 0) return;
    std::string buffer(static_cast<size_t>(length) + 1, '\0');
    editor.send(SCI_GETPROPERTY, key, pointer(buffer.data()));
    result.m_pText = edk::host::clone_text(std::string_view(buffer.c_str()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键名",
        .m_szExplain = "散列的键名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取属性",
    .m_szEgName = "GetProperty",
    .m_szExplain = "取指定键名的键值，如果不存在返回空文本",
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

CODESTYLEEDIT_COMMAND(177, codestyleedit_fn_GetProperty)
