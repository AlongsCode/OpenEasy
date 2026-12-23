#include "../library.hpp"

// 命令 3「创建」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        auto* box = rx::get_regex_box(args, argc, 0);
        if (!box) return;
        if (!box->expr) {
            box->expr = new rx::RegexImpl();
        }
        const std::string_view pat = rx::get_text_arg(args, argc, 1);
        const bool case_sensitive = rx::get_bool_arg(args, argc, 2, true);
        const bool ok = box->expr->create(pat, case_sensitive, box->multiline != 0);
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex Create: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "正则表达式文本",
        .m_szExplain = "比如“易语言4\\.0(模块|支持库)?”",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否区分大小写",
        .m_szExplain = "本参数指定这个正则表达式在创建成功后进行匹配、搜索、替换时，是否区分大小写。如果本参数被省略，默认值为“真”",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "Create",
    .m_szExplain = "根据指定的正则表达式文本创建一个正则表达式对象。本对象中的原有内容将被释放。成功返回真；否则返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 3, regex_fnRegexCreate, implement, command)
