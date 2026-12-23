#include "../components.hpp"

// 命令 20「取透明度」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(20,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取透明度",
    .m_szEgName = "GetAlpha",
    .m_szExplain = "取图形组件的透明度。对矢量编辑框无效。值为透明度的百分比(%)，取值范围为0 - 100。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 20, evectoraframe_fn_Vector_GetAlpha,
    implement, command)
