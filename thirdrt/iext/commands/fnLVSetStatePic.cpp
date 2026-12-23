#include "../list_view/control.hpp"

// 命令 55「置状态图片」

namespace {
using namespace iext::list_view;

void setStatePic(Control list, int row, std::optional<int> image) {
    if (row >= 0) set_state_image(list.window, row, image.value_or(-1));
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
        .m_szName = "状态图片索引",
        .m_szExplain = "状态图片索引用于指定“状态图片组”属性中的某张图片。索引值从 0 开始，最大为 14 ， -1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置状态图片",
    .m_szEgName = "SetStatePic",
    .m_szExplain = "设置指定表项的状态图片。如果“是否有检查框”属性为真，调用“置状态图片 (表项索引, 0)”或“置状态图片 (表项索引, 1)”可以设置表项检查框的选中状态（前者为不选中，后者为选中）",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 55, iext_fnLVSetStatePic,
    edk::detail::invoke_thunk<&setStatePic>, command)
