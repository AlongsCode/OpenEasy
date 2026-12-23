#include "../components.hpp"

// 命令 80「取文本」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(80,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取文本",
    .m_szEgName = "GetText",
    .m_szExplain = "取编辑框的文本。成功返回编辑框文本，失败返回空文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 80, evectoraframe_fn_EditText_GetText,
    implement, command)
