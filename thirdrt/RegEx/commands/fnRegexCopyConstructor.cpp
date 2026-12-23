#include "../library.hpp"

// 命令 13「复制构造函数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        auto* dst = rx::get_regex_box(args, argc, 0);
        const auto* src = rx::get_regex_box(args, argc, 1);
        if (!dst) return;
        dst->expr = nullptr;
        dst->multiline = src ? src->multiline : 1;
        if (src && src->expr) {
            dst->expr = new rx::RegexImpl(*src->expr);
        } else {
            dst->expr = new rx::RegexImpl();
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex CopyConstructor: unhandled exception");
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
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制构造函数",
    .m_szEgName = "CopyConstructor",
    .m_szExplain = "“正则表达式”类型的复制构造函数。隐藏",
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

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 13, regex_fnRegexCopyConstructor, implement, command)
