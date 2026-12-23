#include "../units/tree.hpp"

// 命令 6「置项目文本」

namespace {
using namespace iext::units;

bool setText(Receiver<Tree> c, int index, std::string_view value) {
    auto text = edk::os::to_wide(value);
    TVITEMW item{};
    item.hItem = c->at(index);
    item.mask = TVIF_TEXT;
    item.pszText = text.data();
    return c->set(item);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "0 为项目一，1 为项目二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "欲置入的项目文本",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置项目文本",
    .m_szEgName = "SetText",
    .m_szExplain = "设置指定项目的文本。成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 6, iext_fnSetText,
    edk::detail::invoke_thunk<&setText>, command)
