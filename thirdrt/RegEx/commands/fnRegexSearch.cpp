#include "../library.hpp"

// 命令 7「搜索」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        rx::SearchResult sr;
        const auto* box = rx::get_regex_box(args, argc, 0);
        const std::string_view text = rx::get_text_arg(args, argc, 1);
        std::size_t start = 0;
        std::size_t length = 0;
        if (box && box->expr && !box->expr->empty() &&
            rx::compute_range(text.size(), args, argc, 2, 3, start, length)) {
            sr = rx::regex_search_slice(*box, text, start, length);
        }
        if (result) {
            result->m_pCompoundData = rx::alloc_search_result_box(std::move(sr));
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex Search: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "欲被搜索的文本",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始搜索位置",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "搜索长度",
        .m_szExplain = "本参数和“起始搜索位置”一起指定搜索的范围。如果本参数被省略，默认值为从“起始搜索位置”到文本结尾的长度",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "搜索",
    .m_szEgName = "Search",
    .m_szExplain = "使用指定的正则表达式搜索指定文本中与该表达式匹配的子文本。注意，出于搜索效率考虑，被搜索的文本没有存放在返回的“搜索结果”中，所以在调用“搜索结果.取匹配文本”和“搜索结果.取子匹配文本”时，请注意给“被搜索的文本”传递的参数应该和对应的本命令的“欲被搜索的文本”参数相同。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::local_type(1),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 7, regex_fnRegexSearch, implement, command)
