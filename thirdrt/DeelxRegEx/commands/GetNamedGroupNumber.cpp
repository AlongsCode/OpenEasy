#include "../library.hpp"

// 命令 13「获取命名分组编号」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    deelx::invoke(13, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "命名分组名",
        .m_szExplain = "命名分组名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarOrOther,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "获取命名分组编号",
    .m_szEgName = "GetNamedGroupNumber",
    .m_szExplain = "通过命名分组名，返回命名分组编号。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(DeelxRegEx, 13, DeelxRegEx_GetNamedGroupNumber,
    implement, command)
