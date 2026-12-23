#include "../components.hpp"

// 命令 88「取字体尺寸」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(88,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取字体尺寸",
    .m_szEgName = "GetFontSize",
    .m_szExplain = "返回编辑框文本在显示是所使用的字体尺寸。成功返回字体尺寸，失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 88, evectoraframe_fn_EditText_GetFontSize,
    implement, command)
