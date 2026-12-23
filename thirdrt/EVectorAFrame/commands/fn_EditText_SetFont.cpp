#include "../components.hpp"

// 命令 86「置字体」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(86,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字体名称",
        .m_szExplain = "设置编辑框文本在显示时使用的字体名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字体大小",
        .m_szExplain = "设置编辑框文本在显示时使用的字体大小。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字体属性",
        .m_szExplain = "设置编辑框文本在显示时使用的字体属性。可以为以下常量值之一或之和：1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置字体",
    .m_szEgName = "SetFont",
    .m_szExplain = "设置编辑框文本的字体名称、字体尺寸、字体属性。",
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

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 86, evectoraframe_fn_EditText_SetFont,
    implement, command)
