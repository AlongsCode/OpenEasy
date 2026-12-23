#include "../components.hpp"

// 命令 28「取实际高度」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(28, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取实际高度",
    .m_szEgName = "GetRealHeight",
    .m_szExplain = "取本窗口用户区域的实际高度，单位为 0.1 毫米。可能有误差。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 28, figures_fn_vgc_GetRealHeight,
    implement, command)
