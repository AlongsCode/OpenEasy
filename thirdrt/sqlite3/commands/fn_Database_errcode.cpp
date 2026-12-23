#include "../library.hpp"

// 命令 37「取错误码」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto db = sq::box_get<sq::Database>(args, argc, 0);
    sq::set_int_result(result, db ? db->errcode() : 0);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取错误码",
    .m_szEgName = "GetLastErrorCode",
    .m_szExplain = "取前面最近一次操作的执行结果的错误代码。如果错误代码为0表示前一次操作成功。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 37, sqlite3_fn_Database_errcode,
    implement, command)
