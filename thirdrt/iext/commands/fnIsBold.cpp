#include "../units/tree.hpp"

// 命令 87「是否已加粗」

namespace {
using namespace iext::units;

bool isBold(Receiver<Tree> c, int index) { return (c->get(c->at(index), TVIF_STATE).state & TVIS_BOLD) != 0; }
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
    .m_szName = "是否已加粗",
    .m_szEgName = "IsBold",
    .m_szExplain = "如果树型框中的指定项目的标题被加粗显示，返回真，否则返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 87, iext_fnIsBold,
    edk::detail::invoke_thunk<&isBold>, command)
