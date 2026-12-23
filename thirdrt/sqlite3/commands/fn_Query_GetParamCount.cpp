#include "../library.hpp"
#include "../sqlite3_query.hpp"

// 命令 185「取参数个数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    sq::query_get_param_count(result, argc, args);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取参数个数",
    .m_szEgName = "GetParameterCount",
    .m_szExplain = "返回当前SQL语句（由“置SQL语句()”或“Sqlite数据库.取记录集()”指定）中所包含的“SQL参数”个数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 185, sqlite3_fn_Query_GetParamCount,
    implement, command)
