#include "../library.hpp"

// 命令 6「取子表达式个数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        const auto* box = rx::get_regex_box(args, argc, 0);
        const std::int32_t count = (box && box->expr) ? box->expr->sub_exp_count() : 0;
        if (result) result->m_int = count;
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex GetSubExpCount: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取子表达式个数",
    .m_szEgName = "GetSubExpCount",
    .m_szExplain = "返回该表达式中子表达式（用圆括号标记）的个数。比如“易语言4\\.0(模块|支持库)?”中包含1个子表达式：“(模块|支持库)”",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 6, regex_fnRegexGetSubExpCount, implement, command)
