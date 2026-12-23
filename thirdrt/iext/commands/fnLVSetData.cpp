#include "../list_view/control.hpp"

// 命令 57「置表项数值」

namespace {
using namespace iext::list_view;

void setData(Control list, int row, std::optional<int> value) {
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.lParam = value.value_or(0);
    list.set_item(row, 0, item);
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
    {
        .m_szName = "表项数值",
        .m_szExplain = "该数值与指定表项相关联。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置表项数值",
    .m_szEgName = "SetData",
    .m_szExplain = "设置与指定表项相关联的数值",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 57, iext_fnLVSetData,
    edk::detail::invoke_thunk<&setData>, command)
