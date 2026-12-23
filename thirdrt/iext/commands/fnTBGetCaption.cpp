#include "../units/bars.hpp"

// 命令 40「取标题」

namespace {
using namespace iext::units;

std::string tBGetCaption(Receiver<Toolbar> c, int index) {
    return c->valid(index) ? c->buttons[index].text : std::string{};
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
};

constexpr abi::cmd_info command{
    .m_szName = "取标题",
    .m_szEgName = "GetCaption",
    .m_szExplain = "取回指定按钮的标题文本",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 40, iext_fnTBGetCaption,
    edk::detail::invoke_thunk<&tBGetCaption>, command)
