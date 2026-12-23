#include "../library.hpp"

// 命令 27「查找匹配W」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    deelx::invoke(27, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "用来匹配的文本",
        .m_szExplain = "Unicode格式，进行匹配的字符串",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "开始查找匹配的位置",
        .m_szExplain = "开始查找匹配的位置.",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "查找匹配W",
    .m_szEgName = "MatchW",
    .m_szExplain = "通过 “搜索结果” 对象，可以得知是否匹配成功。如果成功，通过 “搜索结果” 对象可以获取捕获信息。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(1),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(DeelxRegEx, 27, DeelxRegEx_MatchW,
    implement, command)
