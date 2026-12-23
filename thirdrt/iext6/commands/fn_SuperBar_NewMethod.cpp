#include "../library.hpp"

// 命令 0「」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(abi::mdata_inf *result, [[maybe_unused]] std::int32_t argc, [[maybe_unused]] abi::mdata_inf *args) {
    // 原库隐藏测试方法获取接收组件后返回假。
    if (result)
        result->m_bool = FALSE;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "",
    .m_szEgName = "",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext6, 0, iext6_fn_SuperBar_NewMethod, implement, command)
