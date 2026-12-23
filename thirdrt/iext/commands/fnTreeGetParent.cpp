#include "../units/tree.hpp"

// 命令 83「取父项目」

namespace {
using namespace iext::units;

int treeGetParent(Receiver<Tree> c, int index) {
    auto h = c->at(index);
    return h ? c->index(TreeView_GetParent(c->window, h)) : -1;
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
    .m_szName = "取父项目",
    .m_szEgName = "GetParent",
    .m_szExplain = "返回指定项目的父项目索引。如果该项目为顶层项目，将返回 -1 ",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 83, iext_fnTreeGetParent,
    edk::detail::invoke_thunk<&treeGetParent>, command)
