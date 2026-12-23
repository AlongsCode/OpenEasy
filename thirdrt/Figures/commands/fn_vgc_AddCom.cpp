#include "../components.hpp"

// 命令 26「加入图形」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(26, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "图形类型",
        .m_szExplain = "可以为枚举类型“图形类型”中的常量值之一。如果被省略，默认为“#图形类型.矩形”",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入图形",
    .m_szEgName = "AddFigure",
    .m_szExplain = "在当前文档的左上角加入指定类型的图形。添加成功返回添加后的图形索引，添加失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 26, figures_fn_vgc_AddCom,
    implement, command)
