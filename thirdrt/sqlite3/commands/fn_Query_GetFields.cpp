#include "../library.hpp"
#include "../sqlite3_query.hpp"

// 命令 211「取所有字段」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    sq::query_get_fields(result, argc, args);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取所有字段",
    .m_szEgName = "GetFields",
    .m_szExplain = "返回所有字段名称组成的一维文本数组",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray |
                static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 211, sqlite3_fn_Query_GetFields,
    implement, command)
