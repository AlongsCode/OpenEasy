#include "../list_view/control.hpp"

// 命令 66「全部删除」

namespace {
using namespace iext::list_view;

void removeAll(Control list) {
    ListView_DeleteAllItems(list.window);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "全部删除",
    .m_szEgName = "RemoveAll",
    .m_szExplain = "删除所有的表项",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 66, iext_fnLVRemoveAll,
    edk::detail::invoke_thunk<&removeAll>, command)
