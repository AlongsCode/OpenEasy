#include "../library.hpp"

// 命令 5「取文本」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        const auto* box = rx::get_regex_box(args, argc, 0);
        const std::string pat = (box && box->expr) ? box->expr->text() : std::string{};
        if (result) result->m_pText = edk::host::clone_text(pat);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex GetText: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取文本",
    .m_szEgName = "GetText",
    .m_szExplain = "返回以文本形式表示的正则表达式。如果该对象尚未创建，则返回空文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 5, regex_fnRegexGetText, implement, command)
