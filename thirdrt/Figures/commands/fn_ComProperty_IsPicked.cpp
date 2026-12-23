#include "../components.hpp"

// 命令 104「是否已选中」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(104, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否已选中",
    .m_szEgName = "IsPicked",
    .m_szExplain = "判断本对象中所引用的第一个图形是否已被选中。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 104, figures_fn_ComProperty_IsPicked,
    implement, command)
