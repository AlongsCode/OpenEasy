#include "../list_view/window.hpp"

// 命令 90「排序」

namespace {
using namespace iext::list_view;

bool sort(Control list, std::optional<int> column, std::optional<bool> descending) {
    auto state = window_state(list.window);
    if (!state || state->props.view != 3) return false;
    state->sort_rows(column.value_or(0), descending.value_or(false));
    return true;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列索引",
        .m_szExplain = "指定按哪一列的内容排序，索引值从 0 开始。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否降序",
        .m_szExplain = "为真时按从大到小排序，为假时按从小到大排序。如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "排序",
    .m_szEgName = "Sort",
    .m_szExplain = "按指定列的内容对报表列表框中的表项排序。纯数字内容按数值大小比较，其余内容按系统自然排序规则比较，并在表头显示排序箭头。仅在报表模式下有效，成功返回真",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 90, iext_fnLVSort,
    edk::detail::invoke_thunk<&sort>, command)
