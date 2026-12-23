#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 111「跳过」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    const std::int32_t delta = sq::get_int_arg(args, argc, 1, 1);
    if (!table || !table->is_open() || delta == 0) {
        sq::set_bool_result(result, false);
        return;
    }
    const std::int64_t target =
        static_cast<std::int64_t>(table->record_no) + static_cast<std::int64_t>(delta);
    sq::set_bool_result(result, sq::table_goto_record(*table, target));
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "欲跳过的记录数",
        .m_szExplain = "参数值如果为负数，则向前移动，否则向后移动。如果本参数被省略，默认值为 1 ，即向后移动一条记录。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "跳过",
    .m_szEgName = "Skip",
    .m_szExplain = "将当前记录指针向前或者向后移动数条记录。执行成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 111, sqlite3_fn_Table_Skip,
    implement, command)
