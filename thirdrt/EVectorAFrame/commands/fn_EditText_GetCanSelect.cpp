#include "../components.hpp"

// 命令 92「是否可选择文本」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(92,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否可选择文本",
    .m_szEgName = "GetCanSelect",
    .m_szExplain = "返回编辑框文本的可选择属性。真为可选择文本、假为不可选择文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 92, evectoraframe_fn_EditText_GetCanSelect,
    implement, command)
