#include "command.hpp"

// 命令 11「关闭」

namespace {
void fnClose([[maybe_unused]] abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto dialog = a.unit<FindDialog>();
    if (!dialog)
        return;
    dialog->close();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "关闭",
    .m_szEgName = "Close",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 11, vclbase_Close, vclbase::run_command<&fnClose>, command)
