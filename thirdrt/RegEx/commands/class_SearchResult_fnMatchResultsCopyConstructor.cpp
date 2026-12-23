#include "../library.hpp"

// 命令 14「复制构造函数」
// 所属类 edk_lib::regex_lib::SearchResult

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        auto* dst = rx::get_search_result_box(args, argc, 0);
        const auto* src = rx::get_search_result_box(args, argc, 1);
        if (!dst) return;
        dst->ptr = nullptr;
        if (src && src->ptr) {
            dst->ptr = new rx::SearchResult(*src->ptr);
        } else {
            dst->ptr = new rx::SearchResult();
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("SearchResult CopyConstructor: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "源对象",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(1),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制构造函数",
    .m_szEgName = "CopyConstructor",
    .m_szExplain = "“搜索结果”类型的复制构造函数。隐藏",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy
        | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 14, regex_fnMatchResultsCopyConstructor, implement, command)
