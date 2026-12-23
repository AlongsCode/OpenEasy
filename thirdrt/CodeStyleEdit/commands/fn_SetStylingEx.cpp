#include "command.hpp"

// 命令 86「置扩展风格文本」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    if (!args.has(2) || !args.data[2].m_ppAryData) return;
    const edk::array_view<std::uint8_t> styles(*args.data[2].m_ppAryData);
    const auto count = std::min<size_t>(styles.size(), std::max(0, args.integer(1)));
    std::vector<std::uint8_t> buffer(count);
    for (size_t i = 0; i < count; ++i) buffer[i] = styles[i];
    if (count) editor.send(SCI_SETSTYLINGEX, count, pointer(buffer.data()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "长度",
        .m_szExplain = "指定长度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "风格数组",
        .m_szExplain = "风格数组。",
        .m_dtType = abi::sdt_byte,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置扩展风格文本",
    .m_szEgName = "SetStylingEx",
    .m_szExplain = "设置扩展风格文本",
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

CODESTYLEEDIT_COMMAND(86, codestyleedit_fn_SetStylingEx)
