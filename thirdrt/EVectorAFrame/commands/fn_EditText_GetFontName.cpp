#include "../components.hpp"

// 命令 87「取字体名称」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(87,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取字体名称",
    .m_szEgName = "GetFontName",
    .m_szExplain = "返回编辑框文本在显示时所使用的字体名称。成功返回字体名称，失败返回空文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 87, evectoraframe_fn_EditText_GetFontName,
    implement, command)
