#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 143「读字段日期时间值」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    sq::table_get_field_typed_value(abi::sdt_date_time, result, argc, args);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "字段名称或位置",
        .m_szExplain = "指定欲读取的字段，可以为一个字段名称文本或者一个字段位置数值，字段位置数值从1开始。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "执行结果",
        .m_szExplain = "如果提供本参数，其中将存放本方法执行结果——成功为“真”，失败为“假”。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "读字段日期时间值",
    .m_szEgName = "GetFieldDatetimeValue",
    .m_szExplain = "读取当前记录中指定字段的值，并转换为日期时间型数据后返回。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_date_time,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 143, sqlite3_fn_Table_GetFieldDatetimeValue,
    implement, command)
