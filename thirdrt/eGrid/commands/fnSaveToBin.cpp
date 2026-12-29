#include "command.hpp"

// 命令 78「存到字节集」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    edk::bytes data;
    if (!grid->save_binary(data))
        data.clear();
    result->m_dtDataType = abi::sdt_bin;
    result->m_pBin = edk::host::clone_bin(data);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "存到字节集",
    .m_szEgName = "SaveToBin",
    .m_szExplain = "将表格中所有现有数据保存到字节集中。失败返回空字节集。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 78, egrid_fnSaveToBin,
    egrid::run_command<&implement>, command)
