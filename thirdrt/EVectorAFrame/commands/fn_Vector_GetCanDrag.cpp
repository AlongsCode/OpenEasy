#include "../components.hpp"

// 命令 24「取是否可拖拽」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(24,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取是否可拖拽",
    .m_szEgName = "GetCanDrag",
    .m_szExplain = "取组件是否可拖拽。可拖拽返回真，不可拖拽返回假。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 24, evectoraframe_fn_Vector_GetCanDrag,
    implement, command)
