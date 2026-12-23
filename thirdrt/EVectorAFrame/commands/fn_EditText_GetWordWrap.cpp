#include "../components.hpp"

// 命令 94「是否自动换行」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(94,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否自动换行",
    .m_szEgName = "GetWordWrap",
    .m_szExplain = "返回编辑框文本的自动换行属性。真为自动换行、假为不自动换行。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 94, evectoraframe_fn_EditText_GetWordWrap,
    implement, command)
