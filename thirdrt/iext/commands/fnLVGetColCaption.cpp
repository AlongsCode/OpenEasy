#include "../list_view/control.hpp"

// 命令 71「取列标题」

namespace {
using namespace iext::list_view;

std::string getColCaption(Control list, int column) {
    return edk::os::from_wide(list.column_caption(column));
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
    .m_szName = "取列标题",
    .m_szEgName = "GetColCaption",
    .m_szExplain = "返回报表型列表框中指定列的标题",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 71, iext_fnLVGetColCaption,
    edk::detail::invoke_thunk<&getColCaption>, command)
