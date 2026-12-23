#include "../components.hpp"

// 命令 70「取边线」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(70, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "线的类型",
        .m_szExplain = "0: 空线; 1: 圆头实线; 2: 方头实线; 3: 虚线; 4: 点线; 5: 点划线; 6: 双点划线;",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "线的颜色",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "线的宽度",
        .m_szExplain = "单位：“磅”。如果此值为0，则线的宽度为一个象素宽度。如果不想显示边线，请设置“线的类型”参数为0（空线）。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取边线",
    .m_szEgName = "GetLine",
    .m_szExplain = "",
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

EDK_DEFINE_NAMED_RAW_CMD(Figures, 70, figures_fn_ComProperty_GetLine,
    implement, command)
