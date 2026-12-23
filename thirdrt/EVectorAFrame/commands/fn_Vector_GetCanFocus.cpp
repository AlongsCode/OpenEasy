#include "../components.hpp"

// 命令 26「取是否可停留焦点」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(26,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取是否可停留焦点",
    .m_szEgName = "GetCanFocus",
    .m_szExplain = "取组件是否可停留焦点。可停留返回真，不可停留返回假。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 26, evectoraframe_fn_Vector_GetCanFocus,
    implement, command)
