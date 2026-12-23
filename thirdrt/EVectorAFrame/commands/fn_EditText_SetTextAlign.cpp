#include "../components.hpp"

// 命令 99「置对齐方式」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(99,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "对齐方式",
        .m_szExplain = "要设置的编辑框文本的对齐方式。可以为以下常量值之一：0、左对齐；1、右对齐；2、居中对齐。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置对齐方式",
    .m_szEgName = "SetTextAlign",
    .m_szExplain = "设置编辑框文本的对齐方式。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 99, evectoraframe_fn_EditText_SetTextAlign,
    implement, command)
