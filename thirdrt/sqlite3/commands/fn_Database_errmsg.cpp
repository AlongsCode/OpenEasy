#include "../library.hpp"

// 命令 38「取错误文本」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        sq::set_text_result(result, db ? db->errmsg_host() : std::string{});
    } catch (...) {
        sq::set_text_result(result, {});
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取错误文本",
    .m_szEgName = "GetLastErrorText",
    .m_szExplain = "取前面最近一次操作的执行结果的错误信息文本。如果前一次操作成功或本方法调用失败，将返回空文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 38, sqlite3_fn_Database_errmsg,
    implement, command)
