#include "../list_view/control.hpp"

// 命令 59「取已选择表项数」

namespace {
using namespace iext::list_view;

int getSelCount(Control list) {
    return ListView_GetSelectedCount(list.window);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取已选择表项数",
    .m_szEgName = "GetSelCount",
    .m_szExplain = "返回当前已被选择表项的数目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 59, iext_fnLVGetSelCount,
    edk::detail::invoke_thunk<&getSelCount>, command)
