#include "../components.hpp"

// 命令 114「置图形」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(114,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "状态序号",
        .m_szExplain = "按钮的状态序号。可以为以下值之一：0 - 弹起；1 - 指针经过；2 - 按下；3 - 点击。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "元素序号",
        .m_szExplain = "要设置的矢量元素的序号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图形",
        .m_szExplain = "要设置的图形。",
        .m_dtType = abi::local_type(4),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置图形",
    .m_szEgName = "SetShape",
    .m_szExplain = "设置指定状态序号按钮中指定序号的图形。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 114, evectoraframe_fn_Button_SetShape,
    implement, command)
