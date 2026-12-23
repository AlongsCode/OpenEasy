#include "../list_view/control.hpp"

// 命令 58「取被选择表项」

namespace {
using namespace iext::list_view;

std::vector<int> getSelItems(Control list) {
    std::vector<int> selected;
    for (int row = -1; (row = ListView_GetNextItem(list.window, row, LVNI_SELECTED)) != -1;)
        selected.push_back(row);
    return selected;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取被选择表项",
    .m_szEgName = "GetSelItems",
    .m_szExplain = "返回一个整数数组，內含所有当前被选择表项的位置索引。如果当前没有被选择表项，返回空数组",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 58, iext_fnLVGetSelItems,
    edk::detail::invoke_thunk<&getSelItems>, command)
