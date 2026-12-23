#include "../list_view/control.hpp"

// 命令 56「置缩进数目」

namespace {
using namespace iext::list_view;

void setIndent(Control list, int row, std::optional<int> value) {
    LVITEMW item{};
    item.mask = LVIF_INDENT;
    item.iIndent = value.value_or(0);
    list.set_item(row, 0, item);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "表项索引",
        .m_szExplain = "用于指定列表框中的某一项目，索引值从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "缩进数目",
        .m_szExplain = "“缩进数目”仅在报表型列表框才有效，用作指定显示时在表项首部增加的空白数。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置缩进数目",
    .m_szEgName = "SetIndent",
    .m_szExplain = "设置指定表项的缩进数目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 56, iext_fnLVSetIndent,
    edk::detail::invoke_thunk<&setIndent>, command)
