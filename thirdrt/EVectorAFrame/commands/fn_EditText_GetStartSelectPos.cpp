#include "../components.hpp"

// 命令 102「取起始选择位置」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(102,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取起始选择位置",
    .m_szEgName = "GetStartSelectPos",
    .m_szExplain = "返回编辑框选择区域的起始选择位置。如当前没有选择区域，则返回当前光标位置。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 102, evectoraframe_fn_EditText_GetStartSelectPos,
    implement, command)
