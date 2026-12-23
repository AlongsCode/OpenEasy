#include "../library.hpp"

// 命令 148「取表名」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        if (!table || !table->is_open() || table->table_name_utf8.empty()) {
            sq::set_text_result(result, {});
            return;
        }
        sq::set_text_result(result, sq::utf8_to_host(table->table_name_utf8));
    } catch (...) {
        sq::set_text_result(result, {});
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取表名",
    .m_szEgName = "GetTableName",
    .m_szExplain = "返回当前已打开的表名。如果表已被关闭，将返回空文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 148, sqlite3_fn_Table_GetTableName,
    implement, command)
