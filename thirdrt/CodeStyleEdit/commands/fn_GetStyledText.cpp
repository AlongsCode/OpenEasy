#include "command.hpp"

// 命令 5「取指定范围风格文本」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const auto length = static_cast<int>(editor.send(SCI_GETLENGTH));
    const int first = std::clamp(args.integer(1), 0, length);
    const int last = std::clamp(args.integer(2), 0, length);
    if (last < first || args.integer(2) < args.integer(1)) return;
    std::vector<std::uint8_t> bytes(static_cast<size_t>(last - first) * 2 + 2);
    TextRange range{{first, last}, reinterpret_cast<char *>(bytes.data())};
    const auto copied = editor.send(SCI_GETSTYLEDTEXT, 0, pointer(&range));
    result.m_pBin = edk::host::clone_bin(std::span(bytes).first(static_cast<size_t>(copied) + 2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "开始位置",
        .m_szExplain = "获得文本的开始位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "结束位置",
        .m_szExplain = "获得文本的结束位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取指定范围风格文本",
    .m_szEgName = "GetStyledText",
    .m_szExplain = "取代码风格编辑框中的指定开始及结束范围的风格文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(5, codestyleedit_fn_GetStyledText)
