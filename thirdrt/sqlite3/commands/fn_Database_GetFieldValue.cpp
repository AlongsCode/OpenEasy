#include "../library.hpp"

// 命令 54「读字段值」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        if (!args || argc < 5) {
            sq::set_bool_result(result, false);
            return;
        }
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        const auto table_name = sq::get_text_arg(args, argc, 1);
        const auto where_cond = sq::get_text_arg(args, argc, 3);
        if (!db || !table_name.has_value() || table_name->empty()) {
            sq::set_bool_result(result, false);
            return;
        }
        sq::set_bool_result(
            result, db->get_field_value(*table_name, args[2], where_cond, &args[4]));
    } catch (...) {
        sq::set_bool_result(result, false);
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "表名称",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字段名称或位置",
        .m_szExplain = "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从1开始。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "查询条件",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "字段值",
        .m_szExplain = "其中将存放取得的字段值。如果必要，将自动进行适当的数据类型转换。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "读字段值",
    .m_szEgName = "GetFieldValue",
    .m_szExplain = "读取指定表或视图中指定字段的值，并写入第四个参数“字段值”。如果“查询条件”参数指定不当或未指定，有可能导致产生多个满足查询条件的记录，此时将取第一条记录的指定字段值。执行成功返回“真”，失败返回“假”。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 54, sqlite3_fn_Database_GetFieldValue,
    implement, command)
