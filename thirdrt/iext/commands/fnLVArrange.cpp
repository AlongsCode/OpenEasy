#include "../list_view/control.hpp"

// 命令 70「排列图标」

namespace {
using namespace iext::list_view;

void arrange(Control list) {
    ListView_Arrange(list.window, LVA_DEFAULT);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "排列图标",
    .m_szEgName = "Arrange",
    .m_szExplain = "自动排列大图标或小图标列表框中的图标",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 70, iext_fnLVArrange,
    edk::detail::invoke_thunk<&arrange>, command)
