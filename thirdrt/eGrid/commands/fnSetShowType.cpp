#include "command.hpp"

// 命令 35「置图片显示方式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    constexpr std::array modes{PictureMode::Tile, PictureMode::Stretch, PictureMode::Center,
                               PictureMode::Normal, PictureMode::Scale};
    const int col = a.integer(1), choice = a.integer(2);
    if (valid_col(*grid, col) && grid->column(col).type == CellType::Picture && choice >= 1 && choice <= static_cast<int>(modes.size())) {
        grid->column(col).picture = modes[choice - 1];
        grid->redraw();
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "需要置图片显示方式的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "显示方式",
        .m_szExplain = "图片型单元格的显示方式，值为以下常量值之一: 1、#表格常量.平铺； 2、#表格常量.拉伸； 3、#表格常量.居中；4、#表格常量.左上角；5、#表格常量.适合大小。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置图片显示方式",
    .m_szEgName = "SetShowType",
    .m_szExplain = "设置图片型单元格的显示方式。成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 35, egrid_fnSetShowType,
    egrid::run_command<&implement>, command)
