#include "../library.hpp"

// 命令 152「取字段个数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    if (!table || !table->is_open()) {
        sq::set_int_result(result, 0);
        return;
    }
    sq::set_int_result(result, static_cast<std::int32_t>(table->field_names_utf8.size()));
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取字段个数",
    .m_szEgName = "GetFieldCount",
    .m_szExplain = "取表中的字段个数",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 152, sqlite3_fn_Table_GetFieldCount,
    implement, command)
