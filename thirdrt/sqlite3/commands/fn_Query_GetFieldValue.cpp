#include "../library.hpp"
#include "../sqlite3_query.hpp"

// 命令 192「读字段值」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    sq::query_get_field_value(result, argc, args);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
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
    .m_szExplain = "读取当前记录中指定字段的值，并写入第二个参数“字段值”中。执行成功返回“真”，失败返回“假”。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 192, sqlite3_fn_Query_GetFieldValue,
    implement, command)
