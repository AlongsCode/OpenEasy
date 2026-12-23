#include "command.hpp"

// 命令 77「取位置所在列」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const auto length = editor.send(SCI_GETLENGTH);
    result.m_int = static_cast<int>(editor.send(SCI_GETCOLUMN,
        static_cast<WPARAM>(std::clamp<LRESULT>(args.integer(1), 0, length))));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "指定位置",
        .m_szExplain = "指定的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取位置所在列",
    .m_szEgName = "GetColumn",
    .m_szExplain = "取得指定位置所在的列，如果位置超出文档长，则返回文档最后所在列",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(77, codestyleedit_fn_GetColumn)
