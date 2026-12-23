#include "../library.hpp"

// 命令 15「替换」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text({});
    }
    try {
        const auto* box = rx::get_regex_box(args, argc, 0);
        const std::string_view text = rx::get_text_arg(args, argc, 1);
        const std::string_view fmt  = rx::get_text_arg(args, argc, 2);
        std::size_t start = 0;
        std::size_t length = 0;
        if (!box || !box->expr || box->expr->empty() ||
            !rx::compute_range(text.size(), args, argc, 3, 4, start, length)) {
            return;
        }
        const bool include_unmatched = rx::get_bool_arg(args, argc, 5, true);
        const bool replace_all       = rx::get_bool_arg(args, argc, 6, true);
        const std::string out = rx::regex_replace_slice(
            *box, text, fmt, start, length, include_unmatched, replace_all);
        if (result && !out.empty()) {
            edk::host::free(result->m_pText);
            result->m_pText = edk::host::clone_text(out);
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex Replace: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "欲被替换的文本",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "替换格式",
        .m_szExplain = "本参数指定替换的具体方式。比如“<font color = gray>$1</font>”表示把第一个子表达式所匹配的文本显示为灰色（在HTML中）",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始替换位置",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "替换长度",
        .m_szExplain = "本参数和“起始替换位置”一起指定替换的范围。如果本参数被省略，默认值为从“起始替换位置”到文本结尾的长度",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否包含不匹配部分",
        .m_szExplain = "本参数指定替换结果中是否包含与正则表达式不匹配的部分。如果本参数为假，则不匹配部分将被抛弃",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否全部替换",
        .m_szExplain = "如果本参数为真，则参数1中所有匹配的子文本均被替换，否则仅第一个匹配的子文本被替换",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "替换",
    .m_szEgName = "Replace",
    .m_szExplain = "使用指定的正则表达式搜索指定文本中与该表达式匹配的子文本，并按照指定的格式进行替换。返回替换后的文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 15, regex_fnRegexReplace, implement, command)
