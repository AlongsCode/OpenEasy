#include "../list_view/control.hpp"

// 命令 67「查找表项」

namespace {
using namespace iext::list_view;

int find(Control list, std::string_view text, std::optional<int> start, std::optional<bool> exact, std::optional<int> column) {
    const auto needle = edk::os::decode_to_ostring(text);
    const int first = std::max(0, start.value_or(0));
    const int index = column.value_or(0);
    LVFINDINFOW search{};
    search.flags = exact.value_or(true) ? LVFI_STRING : LVFI_PARTIAL;
    search.psz = needle.c_str();
    if (index <= 0 || index >= list.columns()) {
        int match = ListView_FindItem(list.window, first - 1, &search);
        if (match >= 0 || index != -1) return match;
    }
    const int end = index == -1 ? list.columns() : index + 1;
    for (int row = first, count = ListView_GetItemCount(list.window); row < count; ++row) {
        for (int col = std::max(1, index); col < end; ++col) {
            const auto caption = list.caption(row, col);
            if (exact.value_or(true) ? caption == needle : caption.starts_with(needle)) return row;
        }
    }
    return -1;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "标题",
        .m_szExplain = "本参数指定欲查找表项的标题文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始查找位置",
        .m_szExplain = "本参数指定查找表项的起始位置。如果本参数被省略，默认值为 0 ，即从首项开始查找",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否精确匹配",
        .m_szExplain = "本参数指定匹配标题文本时是否为精确匹配，如果本参数为假，则只要表项标题首部包含指定文本即认为匹配成功。如果本参数被省略，默认值为真",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "列索引",
        .m_szExplain = "本参数仅在报表模式下有效，用于指定查找表项中的哪一列。如为 -1，表示查找所有列。如果本参数被省略，默认值为 0 ，即查找第一列",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "查找表项",
    .m_szEgName = "Find",
    .m_szExplain = "查找具有指定标题的表项，成功返回被找到表项的位置索引，失败返回 -1 ",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 67, iext_fnLVFind,
    edk::detail::invoke_thunk<&find>, command)
