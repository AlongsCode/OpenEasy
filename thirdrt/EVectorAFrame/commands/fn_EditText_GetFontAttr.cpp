#include "../components.hpp"

// 命令 89「取字体属性」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(89,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取字体属性",
    .m_szEgName = "GetFontAttr",
    .m_szExplain = "返回编辑框文本在显示时所使用字体的属性。返回值为以下常量值之一或之和：1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线。失败返回 -1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 89, evectoraframe_fn_EditText_GetFontAttr,
    implement, command)
