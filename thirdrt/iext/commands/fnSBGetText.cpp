#include "../units/bars.hpp"

// 命令 23「取文本」

namespace {
using namespace iext::units;

std::string sBGetText(Receiver<Status> c, int index) {
    return c->valid(index) ? c->parts[index].text : std::string{};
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
};

constexpr abi::cmd_info command{
    .m_szName = "取文本",
    .m_szEgName = "GetText",
    .m_szExplain = "取回指定栏目的内容文本",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 23, iext_fnSBGetText,
    edk::detail::invoke_thunk<&sBGetText>, command)
