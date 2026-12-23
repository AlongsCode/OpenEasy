#include "../library.hpp"

// 命令 34「取子匹配文本W」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    deelx::invoke(34, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子表达式索引或名称",
        .m_szExplain = "欲取其值的子表达式。该参数对应与正则表达式中的一个子表达式（以圆括号标记）。子匹配索引从1开始，0表示匹配文本。\r\n\t或者传递文本型的子表达式分组名称，比如“(?<数字>\\d+)(?<小写字母>[a-z]+)(?<大写字母>[A-Z]+)”这样的表达式，可以传递“数字”、“小写字母”等名称。\r\n\t也可以传递字节集形式的参数，当成Unicode格式的名称对待。",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子匹配文本W",
    .m_szEgName = "GetSubMatchTextW",
    .m_szExplain = "取得与正则表达式中某个子表达式匹配的子文本(Unicode格式文本，字节集类型)。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(DeelxRegEx, 34, DeelxRegEx_GetSubMatchTextW,
    implement, command)
