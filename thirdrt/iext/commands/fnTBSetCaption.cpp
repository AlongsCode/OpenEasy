#include "../units/bars.hpp"

// 命令 86「置标题」

namespace {
using namespace iext::units;

void tBSetCaption(Receiver<Toolbar> c, int index, std::optional<std::string_view> value) {
    if (!c->valid(index)) return;
    c->buttons[index].text = value.value_or("");
    c->sync();
    c->render();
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
        .m_szName = "按钮标题",
        .m_szExplain = "如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置标题",
    .m_szEgName = "SetCaption",
    .m_szExplain = "设置指定按钮的标题",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 86, iext_fnTBSetCaption,
    edk::detail::invoke_thunk<&tBSetCaption>, command)
