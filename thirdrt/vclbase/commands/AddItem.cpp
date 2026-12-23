#include "command.hpp"

// 命令 5「加入项目」

namespace {
void fnAddItem(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto combo = a.unit<Combo>();
    if (!combo)
        return;
    ComboItem item;
    item.text = a.text(1);
    item.image = a.integer(2, -1);
    item.selectedImage = a.integer(3, -1);
    item.indent = a.integer(4);
    item.data = a.integer(5);
    result->m_bool = combo->add(std::move(item));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目文本",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "从0开始。该参数省略或为-1表示不指定图片",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中图片索引",
        .m_szExplain = "从0开始。该参数省略或为-1表示不指定图片",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "缩进",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "项目数值",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入项目",
    .m_szEgName = "AddItem",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 5, vclbase_AddItem, vclbase::run_command<&fnAddItem>, command)
