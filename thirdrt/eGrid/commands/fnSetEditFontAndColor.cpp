#include "command.hpp"

// 命令 71「置编辑状态字体和颜色」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    if (a.has(1) && a.data[1].m_pCompoundData) {
        LOGFONTA font{};
        std::memcpy(&font, a.data[1].m_pCompoundData, sizeof(font));
        grid->edit_font = unicode_font(font);
    }
    if (a.has(2))
        grid->edit_fg = static_cast<COLORREF>(a.integer(2));
    if (a.has(3))
        grid->edit_bg = static_cast<COLORREF>(a.integer(3));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字体",
        .m_szExplain = "省略此参数表示不修改字体",
        .m_dtType = 0x00010004u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "文本颜色",
        .m_szExplain = "省略此参数表示不修改文本颜色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "背景颜色",
        .m_szExplain = "省略此参数表示不修改背景颜色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置编辑状态字体和颜色",
    .m_szEgName = "SetEditFontAndColor",
    .m_szExplain = "设置单元格编辑状态下的文本字体和颜色。默认情况下，编辑状态下的文本字体和颜色，与当前正在编辑的单元格的文本字体和颜色一致。用户可在“将被编辑”事件中作出修改。注意，此命令仅在“将被编辑”事件中使用才生效。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 71, egrid_fnSetEditFontAndColor,
    egrid::run_command<&implement>, command)
