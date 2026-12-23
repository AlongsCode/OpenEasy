#include "../list_view/control.hpp"

// 命令 51「取缩进数目」

namespace {
using namespace iext::list_view;

int getIndent(Control list, int row) {
    return list.item(row, 0, LVIF_INDENT).iIndent;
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
    .m_szName = "取缩进数目",
    .m_szEgName = "GetIndent",
    .m_szExplain = "取回指定表项的缩进数目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 51, iext_fnLVGetIndent,
    edk::detail::invoke_thunk<&getIndent>, command)
