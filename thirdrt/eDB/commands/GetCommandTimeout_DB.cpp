#include "../components.hpp"

// 命令 55「取命令超时」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(55, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取命令超时",
    .m_szEgName = "GetCommandTimeout",
    .m_szExplain = "取得命令执行超时时间，以秒为单位",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 55, edb_GetCommandTimeout_DB,
    implement, command)
