#include "../components.hpp"

// 命令 10「保存事务」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(10, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "保存事务",
    .m_szEgName = "CommitTrans",
    .m_szExplain = "保存任何更改并结束当前事务，返回一个逻辑值，如果保存事务成功返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 10, edb_CommitTrans_DB,
    implement, command)
