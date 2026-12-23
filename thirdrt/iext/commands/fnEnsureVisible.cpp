#include "../units/tree.hpp"

// 命令 14「保证显示」

namespace {
using namespace iext::units;

void ensureVisible(Receiver<Tree> c, int index) {
    if (auto h = c->at(index)) TreeView_EnsureVisible(c->window, h);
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
    .m_szName = "保证显示",
    .m_szEgName = "EnsureVisible",
    .m_szExplain = "确保指定项目能够显示出来，如果不能显示，则自动滚动并显示该项目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 14, iext_fnEnsureVisible,
    edk::detail::invoke_thunk<&ensureVisible>, command)
