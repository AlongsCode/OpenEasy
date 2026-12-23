#include "../library.hpp"

// 命令 53「取表定义」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        const auto name = sq::get_text_arg(args, argc, 1);
        if (!db || !name.has_value() || name->empty()) {
            sq::set_text_result(result, {});
            return;
        }
        sq::set_text_result(result, db->get_table_sql(*name));
    } catch (...) {
        sq::set_text_result(result, {});
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "表名称",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取表定义",
    .m_szEgName = "GetTableSql",
    .m_szExplain = "返回创建指定表时所用的SQL语句（CREATE TABLE ...）。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 53, sqlite3_fn_Database_GetTableSql,
    implement, command)
