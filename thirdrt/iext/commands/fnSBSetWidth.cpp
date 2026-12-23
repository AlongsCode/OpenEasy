#include "../units/bars.hpp"

// 命令 34「置宽度」

namespace {
using namespace iext::units;

void sBSetWidth(Receiver<Status> c, int index, int value) {
    if (!c->valid(index)) return;
    c->parts[index].width = std::max(-1, value);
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
        .m_szName = "宽度",
        .m_szExplain = "单位为像素，如果为 -1 ，表示一直到窗口的最右边。如果被省略，默认值为 50 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置宽度",
    .m_szEgName = "SetWidth",
    .m_szExplain = "设置指定栏目的宽度(单位像素)",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 34, iext_fnSBSetWidth,
    edk::detail::invoke_thunk<&sBSetWidth>, command)
