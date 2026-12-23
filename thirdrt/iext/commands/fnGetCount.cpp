#include "../units/tree.hpp"

// 命令 0「取项目数」

namespace {
using namespace iext::units;

int getCount(Receiver<Tree> c) { return TreeView_GetCount(c->window); }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取项目数",
    .m_szEgName = "GetCount",
    .m_szExplain = "返回树型框中所有项目的数目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 0, iext_fnGetCount,
    edk::detail::invoke_thunk<&getCount>, command)
