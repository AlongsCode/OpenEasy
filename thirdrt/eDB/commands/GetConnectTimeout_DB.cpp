#include "../components.hpp"

// 命令 8「取连接超时」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(8, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取连接超时",
    .m_szEgName = "GetConnectTimeout",
    .m_szExplain = "取得连接超时时间，以秒为单位",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 8, edb_GetConnectTimeout_DB,
    implement, command)
