#include "../units/tree.hpp"

// 命令 18「清空」

namespace {
using namespace iext::units;

void clear(Receiver<Tree> c) { TreeView_DeleteAllItems(c->window); }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清空",
    .m_szEgName = "Clear",
    .m_szExplain = "删除树型框中的所有项目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 18, iext_fnClear,
    edk::detail::invoke_thunk<&clear>, command)
