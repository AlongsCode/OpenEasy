#include "../library.hpp"

// 命令 8「构造函数」
// 所属类 edk_lib::regex_lib::SearchResult

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        if (auto* box = rx::get_search_result_box(args, argc, 0)) {
            box->ptr = nullptr;
            box->ptr = new rx::SearchResult();
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("SearchResult Constructor: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "构造函数",
    .m_szEgName = "Constructor",
    .m_szExplain = "“搜索结果”类型的构造函数。隐藏",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct
        | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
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

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 8, regex_fnMatchResultsConstructor, implement, command)
