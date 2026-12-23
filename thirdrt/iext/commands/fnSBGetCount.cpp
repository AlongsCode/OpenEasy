#include "../units/bars.hpp"

// 命令 22「取栏目数」

namespace {
using namespace iext::units;

int sBGetCount(Receiver<Status> c) { return static_cast<int>(c->parts.size()); }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取栏目数",
    .m_szEgName = "GetCount",
    .m_szExplain = "取回状态条中栏目的总数",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 22, iext_fnSBGetCount,
    edk::detail::invoke_thunk<&sBGetCount>, command)
