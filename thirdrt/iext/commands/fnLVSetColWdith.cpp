#include "../list_view/control.hpp"

// 命令 77「置列宽」

namespace {
using namespace iext::list_view;

void setColumnWidth(Control list, int column, std::optional<int> width) {
    ListView_SetColumnWidth(list.window, column, std::max(LVSCW_AUTOSIZE_USEHEADER, width.value_or(LVSCW_AUTOSIZE)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列索引",
        .m_szExplain = "用作指定报表型列表框中项目所处的列，索引值从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列宽",
        .m_szExplain = "本参数指定报表列的宽度，单位为像素。如果参数值提供为 -1 ，则根据列数据最大宽度自动调整列尺寸，如果参数值提供为 -2 ，则根据列标题宽度自动调整列尺寸。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置列宽",
    .m_szEgName = "SetColWdith",
    .m_szExplain = "设置报表型列表框中指定列的宽度",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 77, iext_fnLVSetColWdith,
    edk::detail::invoke_thunk<&setColumnWidth>, command)
