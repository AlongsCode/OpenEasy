#include "../library.hpp"

// 命令 39「取最新插入ID」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto db = sq::box_get<sq::Database>(args, argc, 0);
    sq::set_int64_result(result, db ? db->last_insert_rowid() : 0);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取最新插入ID",
    .m_szEgName = "GetLastInsertRowId",
    .m_szExplain = "取前面最近一次插入的记录的记录ID。记录ID从1开始。如果执行失败将返回0。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int64,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 39, sqlite3_fn_Database_LastInsertRowId,
    implement, command)
