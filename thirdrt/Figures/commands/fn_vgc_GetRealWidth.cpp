#include "../components.hpp"

// 命令 27「取实际宽度」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(27, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取实际宽度",
    .m_szEgName = "GetRealWidth",
    .m_szExplain = "取本窗口用户区域的实际宽度，单位为 0.1 毫米。可能有误差。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 27, figures_fn_vgc_GetRealWidth,
    implement, command)
