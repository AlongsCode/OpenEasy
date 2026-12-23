#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 12「置选择区段落格式」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    set_para_format(w, static_cast<const ParaFormatData *>(args[1].m_pCompoundData));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "段落格式",
        .m_szExplain = "本参数提供欲设置的段落格式",
        .m_dtType = abi::local_type(4),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置选择区段落格式",
    .m_szEgName = "SetSelParaFormat",
    .m_szExplain = "设置当前选择区内所有段落的段落格式",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 12, iext2_fnSetParaFormat, iext2::run_command<implement>, command)
