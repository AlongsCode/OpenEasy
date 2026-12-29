#include "command.hpp"

// 命令 82「取图片数据」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const auto p = position(a);
    edk::bytes image;
    if (grid->valid(p) && grid->type(p) == CellType::Picture)
        image = grid->read_cell(p).image;
    result->m_dtDataType = abi::sdt_bin;
    result->m_pBin = edk::host::clone_bin(image);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行号",
        .m_szExplain = "行号从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列号",
        .m_szExplain = "列号从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取图片数据",
    .m_szEgName = "GetPictureData",
    .m_szExplain = "单元格类型为图片型，返回图片字节集；其它类型返回空字节集。和“取数据”相似，但避免返回通用型出现的数据类型不一致问题",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 82, egrid_fnGetPictureData,
    egrid::run_command<&implement>, command)
