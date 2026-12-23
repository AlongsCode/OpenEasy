#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 8「置默认字符格式」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    set_char_format(w, false, static_cast<const CharFormatData *>(args[1].m_pCompoundData));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字符格式",
        .m_szExplain = "本参数提供欲设置的字符格式",
        .m_dtType = abi::local_type(3),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置默认字符格式",
    .m_szEgName = "SetDefaultCharFormat",
    .m_szExplain = "设置当前默认字符格式，默认字符格式影响编辑框中所有未曾明确设置其字符格式的文本",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 8, iext2_fnSetDefaultCharFormat, iext2::run_command<implement>, command)
