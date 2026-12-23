#include "../components.hpp"

// 命令 25「置是否可拖拽」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(25,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否可拖拽",
        .m_szExplain = "要设置的组件是否可拖拽。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置是否可拖拽",
    .m_szEgName = "SetCanDrag",
    .m_szExplain = "设置组件是否可拖拽。成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 25, evectoraframe_fn_Vector_SetCanDrag,
    implement, command)
