#include "../components.hpp"

// 命令 96「是否允许多行」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(96,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否允许多行",
    .m_szEgName = "GetMultiline",
    .m_szExplain = "返回编辑框文本的是否允许多行属性。真为允许多行显示、假为允许单行显示。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 96, evectoraframe_fn_EditText_GetMultiline,
    implement, command)
