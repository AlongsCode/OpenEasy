#include "../units/tree.hpp"

// 命令 13「收缩」

namespace {
using namespace iext::units;

void collapse(Receiver<Tree> c, int index) {
    if (auto h = c->at(index)) TreeView_Expand(c->window, h, TVE_COLLAPSE);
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
};

constexpr abi::cmd_info command{
    .m_szName = "收缩",
    .m_szEgName = "Collapse",
    .m_szExplain = "缩回指定项目的下属分枝",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 13, iext_fnCollapse,
    edk::detail::invoke_thunk<&collapse>, command)
