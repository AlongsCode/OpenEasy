#include "../units/bars.hpp"

// 命令 19「清空」

namespace {
using namespace iext::units;

void sBClear(Receiver<Status> c) {
    c->parts.clear();
    c->render();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清空",
    .m_szEgName = "Clear",
    .m_szExplain = "删除状态条中的所有栏目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 19, iext_fnSBClear,
    edk::detail::invoke_thunk<&sBClear>, command)
