#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 151「取所有记录」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        if (!table || !table->is_open()) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const bool include_header = sq::get_bool_arg(args, argc, 1, false);
        result->m_pAryData = sq::table_get_content_ary(*table, include_header);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "是否包含表头",
        .m_szExplain = "是否在返回值数组的第一行包含字段名称。如果指定表中没有任何记录，即使本参数为“真”，也将返回空数组。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取所有记录",
    .m_szEgName = "GetContent",
    .m_szExplain = "返回一个二维文本数组，其中存放了表中的所有记录（含所有字段）内容；表中没有记录或操作失败，将返回空数组。如果表中有非文本型字段，将自动转换为文本型（可能丢失部分数据）。本方法与“Sqlite数据库.取表内容()”等效。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray |
                static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 151, sqlite3_fn_Table_GetContent,
    implement, command)
