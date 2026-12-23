#include "../library.hpp"
#include "../sqlite3_query.hpp"

// 命令 186「取所有参数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    sq::query_get_params(result, argc, args);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取所有参数",
    .m_szEgName = "GetParameters",
    .m_szExplain = "返回所有由“SQL参数”的参数名称组成的一维文本数组。如果某“SQL参数”没有名称，则对应的数组成员为空文本。",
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

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 186, sqlite3_fn_Query_GetParams,
    implement, command)
