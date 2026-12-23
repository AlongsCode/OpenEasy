#include "../components.hpp"

// 命令 95「置自动换行」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(95,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "自动换行属性",
        .m_szExplain = "要设置的编辑框文本的自动换行属性。真为自动换行，假为不自动换行。默认值为真。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动换行",
    .m_szEgName = "SetWordWrap",
    .m_szExplain = "设置编辑框文本的自动换行属性。",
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

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 95, evectoraframe_fn_EditText_SetWordWrap,
    implement, command)
