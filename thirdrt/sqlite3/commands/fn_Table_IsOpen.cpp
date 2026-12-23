#include "../library.hpp"

// 命令 104「是否已打开」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto table = sq::box_get<sq::Table>(args, argc, 0);
    sq::set_bool_result(result, table && table->is_open());
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "是否已打开",
    .m_szEgName = "IsOpen",
    .m_szExplain = "判断表是否处理打开状态",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 104, sqlite3_fn_Table_IsOpen,
    implement, command)
