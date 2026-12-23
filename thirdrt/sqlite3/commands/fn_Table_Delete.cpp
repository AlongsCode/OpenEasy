#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 122「删除」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        sq::set_bool_result(result, table && sq::table_delete(*table));
    } catch (...) {
        sq::set_bool_result(result, false);
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "删除",
    .m_szEgName = "Delete",
    .m_szExplain = "删除当前记录。删除成功后，记录指针指向着记录前。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 122, sqlite3_fn_Table_Delete,
    implement, command)
