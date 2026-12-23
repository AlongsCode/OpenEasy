#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 107「到首记录」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    sq::set_bool_result(result, table && sq::table_goto_record(*table, 1));
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "到首记录",
    .m_szEgName = "First",
    .m_szExplain = "移动到表的第一条记录，执行成功返回真，否则返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 107, sqlite3_fn_Table_First,
    implement, command)
