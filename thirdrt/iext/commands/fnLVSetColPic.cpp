#include "../list_view/control.hpp"

// 命令 78「置列图片」

namespace {
using namespace iext::list_view;

void setColPic(Control list, int column, std::optional<int> image) {
    auto col = list.column(column, LVCF_FMT);
    col.mask |= LVCF_IMAGE;
    col.iImage = image.value_or(-1);
    if (col.iImage < 0) col.fmt &= ~LVCFMT_IMAGE;
    else col.fmt |= LVCFMT_IMAGE;
    ListView_SetColumn(list.window, column, &col);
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
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定“表头图片组”属性中的某张图片。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置列图片",
    .m_szEgName = "SetColPic",
    .m_szExplain = "设置报表型列表框中指定列的标志图片",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 78, iext_fnLVSetColPic,
    edk::detail::invoke_thunk<&setColPic>, command)
