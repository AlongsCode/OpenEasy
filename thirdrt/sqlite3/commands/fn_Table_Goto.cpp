#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 112「跳到」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    if (!table || !table->is_open()) {
        sq::set_bool_result(result, false);
        return;
    }
    const std::int32_t rec_no = sq::get_int_arg(args, argc, 1, 0);
    sq::set_bool_result(result, sq::table_goto_record(*table, rec_no));
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "欲跳到的记录号",
        .m_szExplain = "参数值所指定的记录号从 1 开始，即首记录的记录号为 1 ，依此类推。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "跳到",
    .m_szEgName = "Goto",
    .m_szExplain = "改变当前记录指针到指定的记录号。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 112, sqlite3_fn_Table_Goto,
    implement, command)
