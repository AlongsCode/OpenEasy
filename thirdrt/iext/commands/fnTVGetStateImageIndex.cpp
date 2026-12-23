#include "../units/tree.hpp"

// 命令 88「取检查框状态」

namespace {
using namespace iext::units;

int tVGetStateImageIndex(Receiver<Tree> c, int index) { return c->check(c->at(index)); }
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
    .m_szName = "取检查框状态",
    .m_szEgName = "GetStateImageIndex",
    .m_szExplain = "返回值表示检查框中选中状态。默认情况下，0：未选中，1：选中，2：半选中。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 88, iext_fnTVGetStateImageIndex,
    edk::detail::invoke_thunk<&tVGetStateImageIndex>, command)
