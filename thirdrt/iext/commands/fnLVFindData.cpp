#include "../list_view/control.hpp"

// 命令 68「查找表项数值」

namespace {
using namespace iext::list_view;

int findData(Control list, std::optional<int> start, std::optional<int> value) {
    LVFINDINFOW search{};
    search.flags = LVFI_PARAM;
    search.lParam = value.value_or(0);
    return ListView_FindItem(list.window, std::max(0, start.value_or(0)) - 1, &search);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "起始查找位置",
        .m_szExplain = "本参数指定查找表项的起始位置。如果本参数被省略，默认值为 0  ，即从首项开始查找",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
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
    .m_szName = "查找表项数值",
    .m_szEgName = "FindData",
    .m_szExplain = "查找具有指定关联数值的表项，成功返回被找到表项的位置索引，失败返回 -1 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 68, iext_fnLVFindData,
    edk::detail::invoke_thunk<&findData>, command)
