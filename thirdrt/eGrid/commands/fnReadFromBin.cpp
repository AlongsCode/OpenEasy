#include "command.hpp"

// 命令 79「从字节集读」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const auto data = a.bytes(1);
    result->m_bool = !data.empty() && grid->load_binary(data);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "表格数据",
        .m_szExplain = "存到文件、存到字节集所保存的表格数据",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "从字节集读",
    .m_szEgName = "ReadFromBin",
    .m_szExplain = "将指定的字节集数据写入到表格中。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 79, egrid_fnReadFromBin,
    egrid::run_command<&implement>, command)
