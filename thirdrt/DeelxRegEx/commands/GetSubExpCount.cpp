#include "../library.hpp"

// 命令 19「取子表达式个数」

namespace {
// ABI 参数布局见本文件的命令声明。
void fnGetSubExpCount(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    deelx::invoke(19, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取子表达式个数",
    .m_szEgName = "GetSubExpCount",
    .m_szExplain = "返回该表达式中子表达式（用圆括号标记）的个数。（本结果和取最大分组编号相同,只不过是为了更兼容原支持库增加的）",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(DeelxRegEx, 19, DeelxRegEx_GetSubExpCount,
    fnGetSubExpCount, command)
