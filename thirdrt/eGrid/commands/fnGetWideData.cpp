#include "command.hpp"

// 命令 77「取宽文本数据」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    auto text = grid->read_cell(position(a)).text;
    edk::bytes data(text.size() * sizeof(wchar_t));
    if (!text.empty())
        std::memcpy(data.mutable_data(), text.data(), data.size());
    result->m_dtDataType = abi::sdt_bin;
    result->m_pBin = edk::host::clone_bin(data);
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
    .m_szName = "取宽文本数据",
    .m_szEgName = "GetWideData",
    .m_szExplain = "取得指定单元格的宽文本数据，返回字节集类型的Unicode文本。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 77, egrid_fnGetWideData,
    egrid::run_command<&implement>, command)
