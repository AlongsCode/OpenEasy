#include "../list_view/control.hpp"

// 命令 53「置标题」

namespace {
using namespace iext::list_view;

void setCaption(Control list, int row, std::optional<int> column, std::string_view caption) {
    auto text = edk::os::decode_to_ostring(caption);
    LVITEMW item{};
    item.mask = LVIF_TEXT;
    item.pszText = text.data();
    list.set_item(row, column.value_or(0), item);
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
        .m_szName = "列索引",
        .m_szExplain = "用作指定报表型列表框中项目所处的列，索引值从 0 开始，如果当前列表框类型不是报表型列表框，提供 0 值即可。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "标题",
        .m_szExplain = "本参数指定表项或子项的标题文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置标题",
    .m_szEgName = "SetCaption",
    .m_szExplain = "设置指定表项或子项的标题",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 53, iext_fnLVSetCaption,
    edk::detail::invoke_thunk<&setCaption>, command)
