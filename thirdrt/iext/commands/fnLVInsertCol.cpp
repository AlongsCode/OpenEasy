#include "../list_view/control.hpp"

// 命令 80「插入列」

namespace {
using namespace iext::list_view;

int insertCol(Control list, std::optional<int> position, std::string_view caption, std::optional<int> width,
              std::optional<int> align, std::optional<int> image, std::optional<bool> imageOnRight) {
    auto text = edk::os::decode_to_ostring(caption);
    LVCOLUMNW col{};
    col.mask = LVCF_FMT | LVCF_TEXT | LVCF_WIDTH;
    col.fmt = alignment(align.value_or(0)) | (imageOnRight.value_or(false) ? LVCFMT_BITMAP_ON_RIGHT : 0);
    col.pszText = text.data();
    col.cx = width.value_or(50);
    col.iImage = image.value_or(-1);
    if (col.iImage >= 0) {
        col.mask |= LVCF_IMAGE;
        col.fmt |= LVCFMT_IMAGE;
    }
    const int index = position.value_or(-1);
    return ListView_InsertColumn(list.window, index < 0 ? list.columns() : index, &col);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "插入位置",
        .m_szExplain = "指定新列插入时的位置索引，索引值从 0 开始。如果提供 -1 ，则插入到尾部。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "标题",
        .m_szExplain = "本参数指定报表列的标题文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "列宽",
        .m_szExplain = "本参数指定报表列的宽度，单位为像素。如果被省略，默认值为 50 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "对齐方式",
        .m_szExplain = "参数可以为以下常量之一： 0：#左对齐； 1：#中间对齐； 2：#右对齐。如果本参数被省略，默认值为“#左对齐”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定“表头图片组”属性中的某张图片。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片是否居右",
        .m_szExplain = "指定图片是否显示在右边，如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入列",
    .m_szEgName = "InsertCol",
    .m_szExplain = "在报表型列表框中指定位置插入新的列，成功返回新列的位置索引，失败返回 -1 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 80, iext_fnLVInsertCol,
    edk::detail::invoke_thunk<&insertCol>, command)
