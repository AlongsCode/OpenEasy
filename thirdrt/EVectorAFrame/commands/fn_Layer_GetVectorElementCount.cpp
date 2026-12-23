#include "../components.hpp"

// 命令 69「取元素数」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(69,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取元素数",
    .m_szEgName = "GetVectorElementCount",
    .m_szExplain = "取本层所包含的矢量元素的个数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 69, evectoraframe_fn_Layer_GetVectorElementCount,
    implement, command)
