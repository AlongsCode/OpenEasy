#include "../library.hpp"

// 命令 32「执行SQL语句」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        const auto sql = sq::get_text_arg(args, argc, 1);
        if (!db || !sql.has_value() || sql->empty()) {
            sq::set_bool_result(result, false);
            return;
        }
        sq::set_bool_result(result, db->exec_sql(*sql));
    } catch (...) {
        sq::set_bool_result(result, false);
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "欲执行的SQL语句",
        .m_szExplain = "多个SQL语句之间请以半角分号“;”隔开，最后一个SQL语句后面可以不加“;”。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "执行SQL语句",
    .m_szEgName = "ExecuteSQL",
    .m_szExplain = "执行指定的一条或多条SQL语句。执行成功返回真，失败返回假。本方法不能处理带“SQL参数”的SQL语句。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 32, sqlite3_fn_Database_Exec,
    implement, command)
