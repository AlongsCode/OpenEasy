#include "../components.hpp"

// 命令 18「更新」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(18, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "更新",
    .m_szEgName = "Update",
    .m_szExplain = "更新记录，刷新显示，返回一个逻辑值。如果更新成功返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 18, edb_Update_RS,
    implement, command)
