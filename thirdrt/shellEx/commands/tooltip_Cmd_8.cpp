#include "../runtime.hpp"

// 命令 7「置提示字体」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    if(!result)return;
    *result={};
    if(args&&argc>=2)result->m_int=shell_ext::font(args[0].m_int,args[1].m_pCompoundData);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "窗口句柄",
        .m_szExplain = "需要修改提示标签的窗口句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "提示字体",
        .m_szExplain = "需要设置的提示字体，注意角度属性无效。",
        .m_dtType = 0x00010004u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置提示字体",
    .m_szEgName = "SetTooltipFont",
    .m_szExplain = "设置所有控件的提示标签的字体。",
    .m_shtCategory = 1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(shellEx, 7, shellex_tooltip_Cmd_8,
    implement, command)
