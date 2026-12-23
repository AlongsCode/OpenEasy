#include "../list_view/control.hpp"

// 命令 64「插入表项」

namespace {
using namespace iext::list_view;

constexpr int append_at_end = (std::numeric_limits<int>::max)();

int insert(Control list, std::optional<int> position, std::string_view caption,
           std::optional<int> image, std::optional<int> stateImage, std::optional<int> indent, std::optional<int> data) {
    auto text = edk::os::decode_to_ostring(caption);
    LVITEMW item{};
    item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_INDENT | LVIF_PARAM;
    // LVM_INSERTITEM 将超出表尾的索引追加为一行，并返回实际索引。
    item.iItem = append_at_end;
    if (const int index = position.value_or(-1); index >= 0) {
        const int view = GetWindowLongW(list.window, GWL_STYLE) & LVS_TYPEMASK;
        if (view != LVS_ICON && view != LVS_SMALLICON) item.iItem = index;
    }
    item.pszText = text.data();
    item.iImage = std::max(-1, image.value_or(-1));
    item.iIndent = indent.value_or(0);
    item.lParam = data.value_or(0);
    if (stateImage && *stateImage >= -1 && *stateImage <= 14) {
        item.mask |= LVIF_STATE;
        item.stateMask = LVIS_STATEIMAGEMASK;
        item.state = INDEXTOSTATEIMAGEMASK(*stateImage + 1);
    }
    return ListView_InsertItem(list.window, &item);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "插入位置",
        .m_szExplain = "指定新表项插入时的位置索引，索引值从 0 开始。如果提供 -1 ，则插入到列表框的尾部。如果本参数被省略，默认值为 -1。注意，“类型”属性为“大图标列表框”或“小图标列表框”的情况下，将始终在所有表项的最后插入新的表项。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "标题",
        .m_szExplain = "本参数指定表项的标题文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定“图片组”属性中的某张图片。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "状态图片索引",
        .m_szExplain = "状态图片索引用于指定“状态图片组”属性中的某张图片。索引值从 0 开始，最大为 14 ， -1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "缩进数目",
        .m_szExplain = "“缩进数目”仅在报表型列表框才有效，用作指定显示时在表项首部增加的空白数。如果本参数被省略，默认值为 0 ",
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
    .m_szName = "插入表项",
    .m_szEgName = "Insert",
    .m_szExplain = "在指定的位置插入新表项，成功返回新表项的位置索引，失败返回 -1 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 64, iext_fnLVInsert,
    edk::detail::invoke_thunk<&insert>, command)
