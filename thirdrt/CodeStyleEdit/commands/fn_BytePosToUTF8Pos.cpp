#include "command.hpp"

// 命令 181「字节位置到UTF8位置」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const int target = args.integer(1);
    if (target < 0 || target > editor.send(SCI_GETLENGTH)) return;
    int count = 0;
    for (int current = 0; current < target; ++count) {
        const auto lead = static_cast<unsigned char>(editor.send(SCI_GETCHARAT, current));
        const int size = lead < 0xc0 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : lead < 0xf5 ? 4 : 1;
        if (target - current < size) break;
        current += size;
    }
    result.m_int = count;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字节位置",
        .m_szExplain = "以字节作为单位长度的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "字节位置到UTF8位置",
    .m_szEgName = "BytePosToUTF8Pos",
    .m_szExplain = "把字节位置转换为UTF8位置既无论是中文还是英文位置单位都是1，详细信息见上",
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

CODESTYLEEDIT_COMMAND(181, codestyleedit_fn_BytePosToUTF8Pos)
