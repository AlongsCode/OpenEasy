#include "command.hpp"

// 命令 8「取项目数」

namespace {
void fnGetItemCount(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto combo = a.unit<Combo>();
    if (!combo)
        return;
    result->m_int = static_cast<int>(combo->items.size());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取项目数",
    .m_szEgName = "GetItemCount",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 8, vclbase_GetItemCount, vclbase::run_command<&fnGetItemCount>, command)
