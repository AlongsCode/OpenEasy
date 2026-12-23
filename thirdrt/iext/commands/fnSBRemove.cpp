#include "../units/bars.hpp"

// 命令 21「删除栏目」

namespace {
using namespace iext::units;

void sBRemove(Receiver<Status> c, int index) {
    if (!c->valid(index)) return;
    c->parts.erase(c->parts.begin() + index);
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
};

constexpr abi::cmd_info command{
    .m_szName = "删除栏目",
    .m_szEgName = "Remove",
    .m_szExplain = "删除指定的栏目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 21, iext_fnSBRemove,
    edk::detail::invoke_thunk<&sBRemove>, command)
