#include "../units/tree.hpp"

// 命令 1「取缩进层次」

namespace {
using namespace iext::units;

int getIndent(Receiver<Tree> c, int index) { return c->depth(c->at(index)); }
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
    .m_szName = "取缩进层次",
    .m_szEgName = "GetIndent",
    .m_szExplain = "返回指定项目所处缩进层次，层次值从1开始。如果未找到指定项目，返回 0 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 1, iext_fnGetIndent,
    edk::detail::invoke_thunk<&getIndent>, command)
