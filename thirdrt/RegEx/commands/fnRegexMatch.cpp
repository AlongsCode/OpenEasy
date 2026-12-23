#include "../library.hpp"

// 命令 0「匹配」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        const auto* box = rx::get_regex_box(args, argc, 0);
        const bool matched = box ? rx::regex_full_match(*box, rx::get_text_arg(args, argc, 1)) : false;
        if (result) result->m_bool = matched ? 1 : 0;
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex Match: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "用来匹配的文本",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "匹配",
    .m_szEgName = "Match",
    .m_szExplain = "用一个正则表达式来匹配一个文本。如果这个文本符合正则表达式指定的模式，返回真；否则返回假。比如：\r\n        正则表达式.创建 (“易语言4\\.0(模块|支持库)?”)\r\n        信息框 (正则表达式.匹配 (“易语言4.0支持库”), 0, )\r\n    将显示“真”",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 0, regex_fnRegexMatch, implement, command)
