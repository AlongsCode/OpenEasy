#include "../components.hpp"

// 命令 29「取所有图形索引」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(29, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取所有图形索引",
    .m_szEgName = "GetAllComIndex",
    .m_szExplain = "返回由当前文档中所有图形的索引组成的整数数组。第一个图形的索引值为0。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 29, figures_fn_vgc_GetAllComIndex,
    implement, command)
