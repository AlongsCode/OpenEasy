#include "../list_view/control.hpp"

// 命令 62「取消表项选择」

namespace {
using namespace iext::list_view;

void unSelect(Control list, int row) {
    if (row >= 0) ListView_SetItemState(list.window, row, 0, LVIS_SELECTED);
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
    .m_szName = "取消表项选择",
    .m_szEgName = "UnSelect",
    .m_szExplain = "取消对指定表项的选择",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 62, iext_fnLVUnSelect,
    edk::detail::invoke_thunk<&unSelect>, command)
