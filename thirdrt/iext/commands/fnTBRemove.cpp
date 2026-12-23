#include "../units/bars.hpp"

// 命令 38「删除按钮」

namespace {
using namespace iext::units;

void tBRemove(Receiver<Toolbar> c, int index) {
    if (!c->valid(index)) return;
    c->sync();
    c->buttons.erase(c->buttons.begin() + index);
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
};

constexpr abi::cmd_info command{
    .m_szName = "删除按钮",
    .m_szEgName = "Remove",
    .m_szExplain = "删除指定的按钮",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 38, iext_fnTBRemove,
    edk::detail::invoke_thunk<&tBRemove>, command)
