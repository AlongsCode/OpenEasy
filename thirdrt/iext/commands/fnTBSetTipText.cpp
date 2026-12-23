#include "../units/bars.hpp"

// 命令 45「置提示文本」

namespace {
using namespace iext::units;

void tBSetTipText(Receiver<Toolbar> c, int index, std::optional<std::string_view> value) {
    if (!c->valid(index)) return;
    c->buttons[index].tip = value.value_or("");
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "按钮索引",
        .m_szExplain = "0 为按钮一，1 为按钮二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "动态提示文本",
        .m_szExplain = "本参数指定当鼠标移动到按钮上并停留一段时间后所动态显示的提示文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置提示文本",
    .m_szEgName = "SetTipText",
    .m_szExplain = "设置指定按钮的提示文本",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 45, iext_fnTBSetTipText,
    edk::detail::invoke_thunk<&tBSetTipText>, command)
