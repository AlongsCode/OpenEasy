#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 110「到上一记录」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    if (!table || !table->is_open()) {
        sq::set_bool_result(result, false);
        return;
    }
    const std::int64_t prev_no = static_cast<std::int64_t>(table->record_no) - 1;
    sq::set_bool_result(result, sq::table_goto_record(*table, prev_no));
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "到上一记录",
    .m_szEgName = "Prior",
    .m_szExplain = "移动到上一条记录，执行成功返回真，否则返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 110, sqlite3_fn_Table_Prior,
    implement, command)
