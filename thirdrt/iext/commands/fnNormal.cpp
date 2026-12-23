#include "../units/tree.hpp"

// 命令 11「取消加粗」

namespace {
using namespace iext::units;

void normal(Receiver<Tree> c, int index) {
    if (auto h = c->at(index)) TreeView_SetItemState(c->window, h, 0, TVIS_BOLD);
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
    .m_szName = "取消加粗",
    .m_szEgName = "Normal",
    .m_szExplain = "将指定项目的标题取消加粗显示",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 11, iext_fnNormal,
    edk::detail::invoke_thunk<&normal>, command)
