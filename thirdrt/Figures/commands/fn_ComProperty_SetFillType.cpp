#include "../components.hpp"

// 命令 82「置填充风格」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(82, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "填充风格",
        .m_szExplain = "0:默认; 1:填充颜色; 2:填充底纹; 3:填充底图; 4:透明。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置填充风格",
    .m_szEgName = "SetFillType",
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

EDK_DEFINE_NAMED_RAW_CMD(Figures, 82, figures_fn_ComProperty_SetFillType,
    implement, command)
