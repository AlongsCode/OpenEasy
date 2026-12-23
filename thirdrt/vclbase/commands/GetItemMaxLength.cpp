#include "command.hpp"

// 命令 25「取最大输入长度」

namespace {
void fnGetItemMaxLength(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    if (auto row = editable_row(*list, a.integer(1)))
        result->m_int = row->maxLength;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "索引",
        .m_szExplain = "从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取最大输入长度",
    .m_szEgName = "GetItemMaxLength",
    .m_szExplain = "取用户可以输入最大的文本长度，单位为字节。失败返回-1。",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 25, vclbase_GetItemMaxLength, vclbase::run_command<&fnGetItemMaxLength>, command)
