#include "../list_view/control.hpp"

// 命令 73「取列宽」

namespace {
using namespace iext::list_view;

int getColWidth(Control list, int column) {
    return ListView_GetColumnWidth(list.window, column);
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
    .m_szName = "取列宽",
    .m_szEgName = "GetColWidth",
    .m_szExplain = "返回报表型列表框中指定列的宽度，如指定列不存在，返回 0 ",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 73, iext_fnLVGetColWidth,
    edk::detail::invoke_thunk<&getColWidth>, command)
