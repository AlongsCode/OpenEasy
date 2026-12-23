#include "command.hpp"

// 命令 34「打开」

namespace {
void fnOpen(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto dialog = a.unit<PictureDialog>();
    if (!dialog)
        return;
    result->m_bool = dialog->open();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "打开",
    .m_szEgName = "Open",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 34, vclbase_Open_3, vclbase::run_command<&fnOpen>, command)
