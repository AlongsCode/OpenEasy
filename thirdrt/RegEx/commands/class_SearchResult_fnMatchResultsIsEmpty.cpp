#include "../library.hpp"

// 命令 10「是否为空」
// 所属类 edk_lib::regex_lib::SearchResult

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        const auto* box = rx::get_search_result_box(args, argc, 0);
        const bool is_empty = !box || !box->ptr || box->ptr->empty();
        if (result) result->m_bool = is_empty ? 1 : 0;
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("SearchResult IsEmpty: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "是否为空",
    .m_szEgName = "IsEmpty",
    .m_szExplain = "如果本对象的内容为空，返回真；否则返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 10, regex_fnMatchResultsIsEmpty, implement, command)
