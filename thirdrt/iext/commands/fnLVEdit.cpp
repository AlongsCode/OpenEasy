#include "../list_view/control.hpp"

// 命令 82「进入编辑」

namespace {
using namespace iext::list_view;

void edit(Control list, int row) {
    SetFocus(list.window);
    ListView_EditLabel(list.window, row);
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
    .m_szName = "进入编辑",
    .m_szEgName = "Edit",
    .m_szExplain = "让指定表项进入编辑状态，执行本命令成功的前提是“允许编辑”属性为真",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 82, iext_fnLVEdit,
    edk::detail::invoke_thunk<&edit>, command)
