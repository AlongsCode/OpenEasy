#include "../units/tree.hpp"

// 命令 12「扩展」

namespace {
using namespace iext::units;

void expand(Receiver<Tree> c, int index) {
    if (auto h = c->at(index)) TreeView_Expand(c->window, h, TVE_EXPAND);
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
    .m_szName = "扩展",
    .m_szEgName = "Expand",
    .m_szExplain = "打开指定项目的下属分枝",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 12, iext_fnExpand,
    edk::detail::invoke_thunk<&expand>, command)
