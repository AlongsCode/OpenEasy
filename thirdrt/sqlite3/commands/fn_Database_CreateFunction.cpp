#include "../library.hpp"

// 命令 40「创建SQL函数todo」

namespace {

void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) noexcept {
    // 原版 sqlite3.fne 未实现该隐藏命令，恒返回假。
    sq::set_bool_result(result, false);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建SQL函数todo",
    .m_szEgName = "CreateSqlFunction",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 40, sqlite3_fn_Database_CreateFunction,
    implement, command)
