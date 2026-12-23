#include "../units/bars.hpp"

// 命令 39「取按钮数」

namespace {
using namespace iext::units;

int tBGetCount(Receiver<Toolbar> c) { return static_cast<int>(c->buttons.size()); }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取按钮数",
    .m_szEgName = "GetCount",
    .m_szExplain = "取回工具条中按钮的总数",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 39, iext_fnTBGetCount,
    edk::detail::invoke_thunk<&tBGetCount>, command)
