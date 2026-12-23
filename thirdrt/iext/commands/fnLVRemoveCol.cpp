#include "../list_view/control.hpp"

// 命令 81「删除列」

namespace {
using namespace iext::list_view;

void removeCol(Control list, int column) {
    ListView_DeleteColumn(list.window, column);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列索引",
        .m_szExplain = "用作指定报表型列表框中项目所处的列，索引值从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除列",
    .m_szEgName = "RemoveCol",
    .m_szExplain = "删除报表型列表框中指定位置处的列",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 81, iext_fnLVRemoveCol,
    edk::detail::invoke_thunk<&removeCol>, command)
