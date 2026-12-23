#include "../components.hpp"

// 命令 98「取对齐方式」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(98,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取对齐方式",
    .m_szEgName = "GetTextAlign",
    .m_szExplain = "返回编辑框文本的对齐方式。可以为以下常量值之一：0、左对齐；1、右对齐；2、居中对齐。失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 98, evectoraframe_fn_EditText_GetTextAlign,
    implement, command)
