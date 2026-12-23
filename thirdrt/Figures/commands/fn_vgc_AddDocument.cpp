#include "../components.hpp"

// 命令 20「加入文档」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(20, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文档名称",
        .m_szExplain = "如果被省略，将自动对其命名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "文档索引",
        .m_szExplain = "指定文档加入位置，索引从0开始。如果被省略或索引不合法，默认为在所有文档之前加入新文档。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入文档",
    .m_szEgName = "AddDocument",
    .m_szExplain = "在指定位置加入新的文档。本控件可以包含多个文档，但同一时刻只能显示其中之一。当前显示的文档由“文档索引”属性决定。加入成功返回加入后的文档索引，加入失败返回-1。",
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

EDK_DEFINE_NAMED_RAW_CMD(Figures, 20, figures_fn_vgc_AddDocument,
    implement, command)
