#include "../list_view/control.hpp"

// 命令 52「取表项数值」

namespace {
using namespace iext::list_view;

int getData(Control list, int row) {
    return static_cast<int>(list.item(row, 0, LVIF_PARAM).lParam);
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
    .m_szName = "取表项数值",
    .m_szEgName = "GetData",
    .m_szExplain = "返回与指定表项相关联的数值。如果该表项不存在，返回 0 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 52, iext_fnLVGetData,
    edk::detail::invoke_thunk<&getData>, command)
