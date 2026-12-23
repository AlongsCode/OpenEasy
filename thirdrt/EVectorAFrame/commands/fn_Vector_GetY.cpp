#include "../components.hpp"

// 命令 6「取纵向位置」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(6,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取纵向位置",
    .m_szEgName = "GetY",
    .m_szExplain = "取组件位于窗口的纵向位置。成功返回纵向位置，失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 6, evectoraframe_fn_Vector_GetY,
    implement, command)
