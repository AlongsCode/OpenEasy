#include "../library.hpp"

// 命令 22「析构函数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) {
        *result = {};
    }
    sq::box_destruct<sq::Database>(args, argc);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "析构函数",
    .m_szEgName = "Destructor",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree |
                static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 22, sqlite3_fn_Database_Destructor,
    implement, command)
