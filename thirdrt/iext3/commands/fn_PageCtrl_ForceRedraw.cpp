#include "../units/arguments.hpp"

// 命令 71「强制刷新」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    u->refresh();
    UpdateWindow(u->window);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "强制刷新",
    .m_szEgName = "ForceRedraw",
    .m_szExplain = "强制刷新高级选择夹及其内部子窗口，确保正常显示",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 71, iext3_fn_PageCtrl_ForceRedraw, iext3::run_command<&implement>, command)
