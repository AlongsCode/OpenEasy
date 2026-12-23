#include "../units/tree.hpp"

// 命令 84「是否有子项目」

namespace {
using namespace iext::units;

bool treeIsHasChild(Receiver<Tree> c, int index) {
    auto h = c->at(index);
    return h && TreeView_GetChild(c->window, h);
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
    .m_szName = "是否有子项目",
    .m_szEgName = "IsHasChild",
    .m_szExplain = "如果指定项目存在子项目，返回真，否则返回假。如果本命令返回真，意味着指定项目的下一项即为此项目的第一个子项目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 84, iext_fnTreeIsHasChild,
    edk::detail::invoke_thunk<&treeIsHasChild>, command)
