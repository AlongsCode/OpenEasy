#include "../units/bars.hpp"

// 命令 32「置文本」

namespace {
using namespace iext::units;

void sBSetText(Receiver<Status> c, int index, std::string_view value) {
    if (!c->valid(index)) return;
    c->parts[index].text = value;
    c->render();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "栏目索引",
        .m_szExplain = "0 为栏目一，1 为栏目二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "栏目文本",
        .m_szExplain = "栏目文本指定栏目中的文本内容。如果本参数被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置文本",
    .m_szEgName = "SetText",
    .m_szExplain = "设置指定栏目的文本",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 32, iext_fnSBSetText,
    edk::detail::invoke_thunk<&sBSetText>, command)
