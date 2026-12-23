#include "../library.hpp"

// 命令 51「取所有表」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        if (!db || !db->is_open()) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const bool include_tables = sq::get_bool_arg(args, argc, 1, true);
        const bool include_views  = sq::get_bool_arg(args, argc, 2, false);
        const bool include_temp   = sq::get_bool_arg(args, argc, 3, false);
        const auto names = db->get_tables(include_tables, include_views, include_temp);
        result->m_pAryData = names.empty() ? edk::make_empty_ary() : edk::make_text_ary(names);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "是否包含表",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否包含视图",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否包含临时表或视图",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取所有表",
    .m_szEgName = "GetTables",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 51, sqlite3_fn_Database_GetTables,
    implement, command)
