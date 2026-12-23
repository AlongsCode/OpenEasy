#include "../components.hpp"

// 命令 30「取选中图形索引」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(30, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取选中图形索引",
    .m_szEgName = "GetPickedComIndex",
    .m_szExplain = "返回由当前文档中所有被选中图形的索引组成的整数数组。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 30, figures_fn_vgc_GetPickedComIndex,
    implement, command)
