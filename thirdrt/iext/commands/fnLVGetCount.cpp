#include "../list_view/control.hpp"

// 命令 63「取表项数」

namespace {
using namespace iext::list_view;

int getCount(Control list) {
    return ListView_GetItemCount(list.window);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取表项数",
    .m_szEgName = "GetCount",
    .m_szExplain = "返回列表框中所有表项的数目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 63, iext_fnLVGetCount,
    edk::detail::invoke_thunk<&getCount>, command)
