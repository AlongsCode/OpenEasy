#include "../list_view/control.hpp"

// 命令 61「选择表项」

namespace {
using namespace iext::list_view;

void select(Control list, int row) {
    if (row < 0) return;
    const UINT state = LVIS_SELECTED | ((GetWindowLongW(list.window, GWL_STYLE) & LVS_SINGLESEL) ? LVIS_FOCUSED : 0);
    ListView_SetItemState(list.window, row, state, state);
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
};

constexpr abi::cmd_info command{
    .m_szName = "选择表项",
    .m_szEgName = "Select",
    .m_szExplain = "选择指定表项",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 61, iext_fnLVSelect,
    edk::detail::invoke_thunk<&select>, command)
