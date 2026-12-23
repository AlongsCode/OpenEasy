#include "../library.hpp"
#include "../sqlite3_table.hpp"

// 命令 136「写字段值」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        if (!args || argc < 3) {
            sq::set_bool_result(result, false);
            return;
        }
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        if (!table) {
            sq::set_bool_result(result, false);
            return;
        }
        const std::int32_t field_idx1 = sq::table_resolve_field_index(*table, args[1]);
        if (field_idx1 < 1) {
            sq::set_bool_result(result, false);
            return;
        }
        sq::set_bool_result(result, sq::table_set_value_by_index(*table, field_idx1, args[2]));
    } catch (...) {
        sq::set_bool_result(result, false);
    }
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
        .m_szExplain = "指定欲写入的值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "写字段值",
    .m_szEgName = "SetFieldValue",
    .m_szExplain = "将第二个参数“字段值”数据写入当前记录中的指定字段。执行成功返回“真”，失败返回“假”。本方法通常在“编辑()”或“插入()”之后、“提交()”之前被调用，且仅当“提交()”调用后数据库才被实际修改。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 136, sqlite3_fn_Table_SetFieldValue,
    implement, command)
