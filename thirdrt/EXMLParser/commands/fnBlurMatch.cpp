#include "../library.hpp"
#include "../exml_api.hpp"

// 命令 23「匹配通配符」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::exml_lib::cmd_BlurMatch(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "匹配文本",
        .m_szExplain = "包含通配符的文本",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "常量文本",
        .m_szExplain = "不包含通配符的普通文本",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "匹配通配符",
    .m_szEgName = "BlurMatch",
    .m_szExplain = "该方法第一个参数包含通配符（*,?），通配符“*”代表零个或多个任意字符，通配符“?”代表一个任意字符，第二个参数是一个不包含通配符的常量字符串，该方法得到匹配字符串和常量字符串的比较结果。比较相等返回真，不等返回假",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EXMLParser, 23, exmlparser_fnBlurMatch,
    implement, command)
