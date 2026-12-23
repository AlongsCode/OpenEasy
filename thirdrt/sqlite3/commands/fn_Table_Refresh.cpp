#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 125「刷新」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        sq::set_bool_result(result, table && sq::table_refresh(*table, false));
    } catch (...) {
        sq::set_bool_result(result, false);
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "刷新",
    .m_szEgName = "Refresh",
    .m_szExplain = "重新从数据库中读取最新数据。一般在其它程序或线程修改了数据库后需调用本方法。注意本方法不改变当前记录号。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 125, sqlite3_fn_Table_Refresh,
    implement, command)
