#include "../list_view/control.hpp"

// 命令 60「是否被选择」

namespace {
using namespace iext::list_view;

bool isSelected(Control list, int row) {
    return ListView_GetItemState(list.window, row, LVIS_SELECTED) != 0;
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
    .m_szName = "是否被选择",
    .m_szEgName = "IsSelected",
    .m_szExplain = "判断指定表项是否已经被选择，如已被选择，返回真，否则返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 60, iext_fnLVIsSelected,
    edk::detail::invoke_thunk<&isSelected>, command)
