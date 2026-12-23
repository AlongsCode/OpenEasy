#include "../list_view/control.hpp"

// 命令 76「置列标题」

namespace {
using namespace iext::list_view;

void setColCaption(Control list, int column, std::string_view caption) {
    auto text = edk::os::decode_to_ostring(caption);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT;
    col.pszText = text.data();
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
        .m_szName = "标题",
        .m_szExplain = "本参数指定报表列的标题文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置列标题",
    .m_szEgName = "SetColCaption",
    .m_szExplain = "设置报表型列表框中指定列的标题",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 76, iext_fnLVSetColCaption,
    edk::detail::invoke_thunk<&setColCaption>, command)
