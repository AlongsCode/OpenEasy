#include "../list_view/control.hpp"

// 命令 69「保证显示」

namespace {
using namespace iext::list_view;

void ensureVisible(Control list, int row) {
    ListView_EnsureVisible(list.window, row, FALSE);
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
    .m_szName = "保证显示",
    .m_szEgName = "EnsureVisible",
    .m_szExplain = "确保指定表项能够显示出来，如果不能显示，则自动滚动并显示该表项",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 69, iext_fnLVEnsureVisible,
    edk::detail::invoke_thunk<&ensureVisible>, command)
